import {rpc, isCanceled, messageOf} from '../bridge';
import {h, icon, show, tracked} from '../dom';
import {CheckBox, Progress, tooltip} from '../controls';

export interface UninstallItem {
    id: string;
    name: string;
    path: string;
    bytes: number;
    blocked: string|null
}
export interface UninstallList {
    items: UninstallItem[];
    running: boolean
}

export const sizeText = (bytes: number) => bytes >= 10 * 1024 ** 3 ? `${Math.round(bytes / 1024 ** 3)} GB`
                                           : bytes >= 1024 ** 3 ? `${(bytes / 1024 ** 3).toFixed(1)} GB`
                                                                : `${Math.max(1, Math.round(bytes / 1024 ** 2))} MB`;

export function uninstallPicker(
    opts: {busy: () => boolean; setBusy : (v: boolean) => void; toast : (text: string) => void; done : () => void}) {
    const close = h('button.chrome-button.ob-close', {type : 'button', title : 'Close'}, '') as HTMLButtonElement;
    const title = h('div.title', {style : {fontSize : '22px', marginTop : '6px'}}, 'Uninstall');
    const list = h('div.uninstall-list');
    const note = h('div.body.uninstall-note');
    const progress = new Progress();
    progress.el.classList.add('uninstall-progress');
    const ok = h('button.btn.primary', {type : 'button', style : {height : '42px', flex : '1'}}, 'Uninstall') as
               HTMLButtonElement;
    const cancel =
        h('button.btn.glass',
          {type : 'button', style : {height : '42px', flex : '1', marginLeft : '10px', borderRadius : '8px'}},
          'Cancel') as HTMLButtonElement;
    const buttons = h('div', {style : {display : 'flex', marginTop : '22px'}}, ok, cancel);
    const el = h('div.ob-modal.hidden',
                 h('div.ob-dialog.glass-strong.uninstall-dialog', close,
                   h('div.ob-head', icon('', 'ob-icon'), h('div.eyebrow.accent', tracked('UNINSTALL'))), title, list,
                   note, progress.el, buttons));

    let data: UninstallList = {items : [], running : false};
    let ticked = new Set<string>();
    let step: 'pick'|'confirm'|'working' = 'pick';

    const picked = () => data.items.filter(i => ticked.has(i.id) && !i.blocked);
    const pathLine = (path: string) => {
        const line = h('div.body.uninstall-path', path);
        tooltip(line, path);
        return line;
    };

    function renderPick() {
        step = 'pick';
        title.textContent = 'Uninstall';
        list.replaceChildren(...data.items.map(item => {
            const box = new CheckBox(item.name, ticked.has(item.id) && !item.blocked, v => {
                if (v)
                    ticked.add(item.id);
                else
                    ticked.delete(item.id);
                renderButtons();
            });
            box.disabled = !!item.blocked || data.running;
            return h('div.uninstall-row' + (item.blocked ? '.blocked' : ''),
                     h('div.uninstall-top', box.el, h('span.body.uninstall-size', sizeText(item.bytes))),
                     pathLine(item.path), item.blocked ? h('div.body.uninstall-why', item.blocked) : null);
        }));
        if (!data.items.length) list.append(h('div.body', 'Nothing to uninstall.'));
        note.textContent = data.running ? 'Close the game first.' : '';
        note.classList.toggle('bad', data.running);
        ok.textContent = 'Uninstall';
        cancel.textContent = data.items.length ? 'Cancel' : 'Close';
        show(ok, data.items.length > 0);
        show(progress.el, false);
        show(buttons, true);
        renderButtons();
    }

    function renderConfirm() {
        step = 'confirm';
        const items = picked();
        const total = items.reduce((sum, i) => sum + i.bytes, 0);
        title.textContent = items.length === 1 ? `Remove ${items[0].name}?` : `Remove ${items.length} items?`;
        list.replaceChildren(...items.map(item => h('div.uninstall-row.confirm',
                                                    h('div.uninstall-top', h('span.strong', item.name),
                                                      h('span.body.uninstall-size', sizeText(item.bytes))),
                                                    pathLine(item.path))));
        const launcher = items.some(i => i.id === 'launcher');
        note.textContent =
            `Frees ${sizeText(total)}. This can't be undone.` + (launcher ? ' RWND closes when it is done.' : '');
        note.classList.remove('bad');
        ok.textContent = 'Uninstall';
        cancel.textContent = 'Back';
        show(ok, true);
        ok.disabled = false;
        ok.focus();
    }

    function renderWorking() {
        step = 'working';
        title.textContent = 'Uninstalling';
        note.textContent = '';
        show(progress.el, true);
        show(buttons, false);
        show(close, false);
    }

    function renderButtons() { ok.disabled = data.running || picked().length === 0; }

    function hide() {
        if (step === 'working') return;
        show(el, false);
        document.removeEventListener('keydown', onKey, true);
    }
    function onKey(e: KeyboardEvent) {
        if (e.key === 'Escape' && !el.classList.contains('hidden')) {
            e.stopPropagation();
            if (step === 'confirm')
                renderPick();
            else
                hide();
        }
    }

    async function run() {
        const ids = picked().map(i => i.id);
        renderWorking();
        opts.setBusy(true);
        try {
            const result = await rpc<{freed : number; launcher : boolean}>('uninstall.run', {items : ids});
            if (result.launcher) return;
            opts.toast(result.freed > 0 ? `Removed. ${sizeText(result.freed)} freed.` : 'Removed.');
        } catch (e) {
            if (!isCanceled(e)) opts.toast(messageOf(e));
        } finally {
            opts.setBusy(false);
            show(close, true);
            step = 'pick';
            hide();
            opts.done();
        }
    }

    close.onclick = () => hide();
    cancel.onclick = () => {
        if (step === 'confirm')
            renderPick();
        else
            hide();
    };
    ok.onclick = () => {
        if (step === 'pick' && picked().length && !data.running)
            renderConfirm();
        else if (step === 'confirm')
            void run();
    };
    el.addEventListener('mousedown', e => {
        if (e.target === el) hide();
    });

    function present(answer: UninstallList, tick: string[] = []) {
        data = answer;
        ticked = new Set(tick);
        show(close, true);
        renderPick();
        show(el, true);
        document.addEventListener('keydown', onKey, true);
    }

    return {
        el,
        async open() {
            if (opts.busy()) {
                opts.toast('Wait for the current task to finish.');
                return;
            }
            try {
                present(await rpc<UninstallList>('uninstall.items'));
            } catch (e) {
                if (!isCanceled(e)) opts.toast(messageOf(e));
            }
        },
        preview(answer: UninstallList, tick: string[], confirm: boolean) {
            present(answer, tick);
            if (confirm) renderConfirm();
        },
    };
}
