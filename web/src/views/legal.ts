import {messageOf, rpc} from '../bridge';
import {closeModal, h, icon, openModal, show, tracked} from '../dom';

export const LegalVersion = '2026-12-10';
export const openLegal = (page: 'terms'|'privacy') => rpc('shell.openWebsite', {path : `legal/${page}`});

export function legalDialog(onAgree: (refused: (e: unknown) => void) => void): HTMLElement {
    const problem = h('div.body.hidden', {role : 'alert', style : {color : 'var(--bad)', marginTop : '12px'}});
    const fail = (text: string) => {
        problem.textContent = text;
        show(problem, true);
    };
    const link = (label: string, page: 'terms'|'privacy') => {
        const button =
            h('button.btn.glass', {type : 'button', style : {height : '42px', flex : '1', borderRadius : '8px'}},
              label) as HTMLButtonElement;
        button.onclick = () => { openLegal(page).catch(e => fail(messageOf(e))); };
        return button;
    };
    const terms = link('Terms of Service', 'terms'), privacy = link('Privacy Policy', 'privacy');
    privacy.style.marginLeft = '10px';
    const agree = h('button.btn.primary', {type : 'button', style : {height : '42px', marginTop : '10px'}},
                    'I agree') as HTMLButtonElement;
    agree.onclick = () => {
        show(problem, false);
        agree.disabled = true;
        onAgree(e => {
            agree.disabled = false;
            fail(messageOf(e));
        });
    };
    return h('div.ob-modal', {style : {zIndex : '49'}},
             h('div.ob-dialog.glass-strong',
               h('div.ob-head', icon('', 'ob-icon'), h('div.eyebrow.accent', tracked('TERMS AND PRIVACY'))),
               h('div.title', {style : {fontSize : '22px', marginTop : '6px'}}, 'Before you play'),
               h('div.body', {style : {marginTop : '4px'}},
                 'By using RWND you agree to our Terms of Service and Privacy Policy.'),
               h('div', {style : {display : 'flex', marginTop : '22px'}}, terms, privacy), agree, problem));
}

export async function showLegalNotice(): Promise<void> {
    let accepted = '';
    try {
        accepted = (await rpc<{accepted : string}>('legal.state')).accepted;
    } catch {
    }
    if (accepted === LegalVersion) return;
    await new Promise<void>(resolve => {
        const el = legalDialog(refused => {
            rpc('legal.accept', {version : LegalVersion}).then(() => {
                closeModal(el);
                el.remove();
                resolve();
            }, refused);
        });
        document.getElementById('root')!.append(el);
        openModal(el, null);
        el.querySelector<HTMLButtonElement>('.btn.primary')?.focus();
    });
}
