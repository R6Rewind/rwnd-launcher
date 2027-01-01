import {messageOf} from './bridge';
import {h, icon} from './dom';

export function avatar(size: number, name: string, url: string|null|undefined, dot?: string|null): HTMLElement {
    const el = h('div.avatar', {style : {width : size + 'px', height : size + 'px'}});
    el.append(h('div.disc'));
    const first = [...(name ?? '').trim() ][0];
    el.append(h('div.initial', {style : {fontSize : size * 0.42 + 'px'}}, first ? first.toUpperCase() : '?'));
    if (url && url.startsWith('https://')) {
        const img =
            h('img', {src : url, alt : '', draggable : false, referrerpolicy : 'no-referrer'}) as HTMLImageElement;
        el.classList.add('loading');
        img.onload = () => el.classList.remove('loading');
        img.onerror = () => {
            img.remove();
            el.classList.remove('loading');
        };
        el.append(img);
    }
    if (dot) {
        const d = size * 0.32;
        el.append(h('div.dot', {style : {width : d + 'px', height : d + 'px', background : dot}}));
    }
    return el;
}

export class Progress {
    readonly el = h('div.progress.indeterminate', h('div.fill'), h('div.sweep'));
    set indeterminate(value: boolean) { this.el.classList.toggle('indeterminate', value); }
    set value(percent: number) {
        (this.el.firstElementChild as HTMLElement).style.width = Math.max(0, Math.min(100, percent)) + '%';
    }
}

export function stateCard(glyph: string, title: string, text = '',
                          action?: {label: string; run : () => void}): HTMLElement {
    const button = action ? h('button.btn.glass', {type : 'button'}, action.label) as HTMLButtonElement : null;
    if (button) button.onclick = () => action!.run();
    return h('div.state-card', h('div.state-mark', icon(glyph)), h('div.strong', title),
             text ? h('div.body', text) : null, button);
}

export class CheckBox {
    readonly el: HTMLElement;
    private on: boolean;
    private enabled = true;
    constructor(label: string, checked: boolean, public onChange?: (v: boolean) => void) {
        this.on = checked;
        this.el = h('div.check', {tabindex : 0, role : 'checkbox'}, h('div.box', icon('')), h('span.label', label));
        this.el.addEventListener('click', () => this.toggle());
        this.el.addEventListener('keydown', e => {
            if (e.key === ' ') {
                e.preventDefault();
                this.toggle();
            }
        });
        this.render();
    }
    get checked() { return this.on; }
    set checked(v: boolean) {
        this.on = v;
        this.render();
    }
    set disabled(v: boolean) {
        this.enabled = !v;
        this.el.classList.toggle('disabled', v);
        this.el.tabIndex = v ? -1 : 0;
        this.el.setAttribute('aria-disabled', String(v));
    }
    private toggle() {
        if (!this.enabled) return;
        this.on = !this.on;
        this.render();
        this.onChange?.(this.on);
    }
    private render() {
        this.el.classList.toggle('checked', this.on);
        this.el.setAttribute('aria-checked', String(this.on));
    }
}

export class Toggle {
    readonly el = h('div.toggle', {tabindex : 0, role: 'switch'}, h('div.track'), h('div.thumb'));
    private on = false;
    private enabled = true;
    constructor(public onChange: (v: boolean) => void) {
        this.el.addEventListener('click', () => this.flip());
        this.el.addEventListener('keydown', e => {
            if (e.key === ' ' || e.key === 'Enter') {
                e.preventDefault();
                this.flip();
            }
        });
        this.checked = false;
    }
    get checked() { return this.on; }
    set checked(v: boolean) {
        this.on = v;
        this.el.classList.toggle('on', v);
        this.el.setAttribute('aria-checked', String(v));
    }
    set disabled(v: boolean) {
        this.enabled = !v;
        this.el.classList.toggle('disabled', v);
        this.el.tabIndex = v ? -1 : 0;
        this.el.setAttribute('aria-disabled', String(v));
    }
    private flip() {
        if (!this.enabled) return;
        this.checked = !this.on;
        this.onChange(this.on);
    }
}

export class Segmented<T extends string|number> {
    readonly el: HTMLElement;
    private buttons: {value: T; el : HTMLElement}[];
    constructor(label: string, options: [ T, string ][], onPick: (value: T) => void) {
        this.buttons = options.map(([ value, text ]) => ({
                                       value,
                                       el : h('button.seg', {
                                           type : 'button',
                                           onclick : () => {
                                               if (this.current !== value) onPick(value);
                                           }
                                       },
                                              h('span.strong', text))
                                   }));
        this.el = h('div.segmented.small', {role : 'group', 'aria-label' : label}, ...this.buttons.map(b => b.el));
    }
    private current?: T;
    set value(v: T) {
        this.current = v;
        for (const b of this.buttons) {
            b.el.classList.toggle('checked', b.value === v);
            b.el.setAttribute('aria-pressed', String(b.value === v));
        }
    }
}

export function settingRow(title: string|HTMLElement, detail: HTMLElement|string, action: HTMLElement,
                           extra?: HTMLElement, tall = false): HTMLElement {
    const text = h('div.text', typeof title === 'string' ? h('div.strong', title) : title,
                   typeof detail === 'string' ? h('div.body', detail) : detail, extra ?? null);
    const isSwitch = action.classList.contains('toggle');
    if (isSwitch) {
        text.addEventListener('click', () => action.click());
        if (typeof title === 'string') action.setAttribute('aria-label', title);
    }
    return h('div.setting' + (tall ? '.tall' : '') + (isSwitch ? '.switch' : ''), text, action);
}
export const settingRule = () => h('div.setting-rule');

const KEY_NAMES: Record<string, string> = {
    Insert : 'Insert',
    Delete : 'Delete',
    Home : 'Home',
    End : 'End',
    PageUp : 'PageUp',
    PageDown : 'PageDown',
    Pause : 'Pause',
    ScrollLock : 'ScrollLock'
};

const keyName = (e: KeyboardEvent) => {
    const code = e.keyCode, place = !code || code === 229;
    if ((code >= 65 && code <= 90) || (code >= 48 && code <= 57)) return String.fromCharCode(code);
    if (/^F([1-9]|1[0-2])$/.test(e.code)) return e.code;
    if (place && /^(Key[A-Z]|Digit[0-9])$/.test(e.code)) return e.code.slice(-1);
    return KEY_NAMES[e.code] ?? (e.key.length !== 1 ? e.key : /[a-z0-9]/i.test(e.key) ? e.code : e.key.toUpperCase());
};
export class KeyCapture {
    readonly el: HTMLElement;
    readonly hint: HTMLElement;
    readonly button: HTMLButtonElement;
    readonly reset: HTMLButtonElement;
    private capturing = false;
    private onKey = (e: KeyboardEvent) => this.pressed(e);

    constructor(private options: {
        label: string; hint : () => string; fallback : () => string; current : () => string;
        save : (key: string|null) => Promise<void>
    }) {
        this.hint = h('div.body', options.hint());
        this.button = h('button.btn.glass.key-capture', {type : 'button'}, options.fallback()) as HTMLButtonElement;
        this.reset =
            h('button.btn.glass', {type : 'button', style : {marginLeft : '8px'}}, icon('\uE72C')) as HTMLButtonElement;
        tooltip(this.reset, () => 'Back to ' + options.fallback());
        this.reset.setAttribute('aria-label', options.label + ': back to the default');
        (this.reset.firstElementChild as HTMLElement).style.margin = '0';
        this.el = h('div', {style : {display : 'flex', alignItems : 'center'}}, this.button, this.reset);
        this.button.onclick = () => {
            if (this.capturing) {
                this.show();
                return;
            }
            this.capturing = true;
            this.button.classList.add('capturing');
            this.button.textContent = 'Press keys';
            this.hint.textContent = 'Esc to cancel.';
            this.hint.style.color = '';
        };
        this.button.onblur = () => {
            if (this.capturing) this.show();
        };
        this.reset.onclick = () => { void this.save(null); };
        window.addEventListener('keydown', this.onKey, true);
    }
    dispose() { window.removeEventListener('keydown', this.onKey, true); }

    show(error?: string) {
        this.capturing = false;
        this.button.classList.remove('capturing');
        this.button.textContent = this.options.current();
        this.button.setAttribute('aria-label', this.options.label + ': ' + this.options.current());
        this.hint.textContent = error ?? this.options.hint();
        this.hint.style.color = error ? 'var(--bad)' : '';
    }
    private async save(key: string|null) {
        try {
            await this.options.save(key);
            this.show();
        } catch (e) {
            this.show(messageOf(e));
        }
    }
    private pressed(e: KeyboardEvent) {
        if (!this.capturing) return;
        e.preventDefault();
        e.stopImmediatePropagation();
        if (e.key === 'Escape') {
            this.show();
            return;
        }
        if ([ 'Shift', 'Control', 'Alt', 'Meta', 'AltGraph', 'OS' ].includes(e.key)) return;
        const text = (e.ctrlKey ? 'Ctrl+' : '') + (e.altKey ? 'Alt+' : '') + (e.shiftKey ? 'Shift+' : '') + keyName(e);
        this.button.textContent = text;
        void this.save(text);
    }
}

export function textBox(value = '', options: {big?: boolean; password?: boolean; maxLength?: number} = {}) {
    const input =
        h('input', {type : options.password ? 'password' : 'text', spellcheck : false, autocomplete : 'off', value}) as
        HTMLInputElement;
    if (options.maxLength) input.maxLength = options.maxLength;
    const box = h('div.textbox' + (options.big ? '.big' : ''), input);
    box.addEventListener('mousedown', e => {
        if (e.target === box) {
            e.preventDefault();
            input.focus();
        }
    });
    return {box, input};
}

let tipTimer = 0, tipWatch = 0;
let tipOwner: HTMLElement|null = null;
function hideTip() {
    clearTimeout(tipTimer);
    clearInterval(tipWatch);
    tipOwner = null;
    document.getElementById('tooltip')!.classList.add('hidden');
}
function showTip(el: HTMLElement, value: string|null, x: number, above: number, below: number) {
    if (!value || !el.isConnected || el.offsetParent === null) return;
    const tip = document.getElementById('tooltip')!;
    tip.textContent = value;
    tip.style.left = '0px';
    tip.style.top = '0px';
    tip.classList.remove('hidden');
    tip.style.left = Math.max(4, Math.min(x, window.innerWidth - tip.offsetWidth - 4)) + 'px';
    tip.style.top =
        Math.max(4, below + tip.offsetHeight > window.innerHeight ? above - tip.offsetHeight : below) + 'px';
    tipOwner = el;
    clearInterval(tipWatch);
    tipWatch = window.setInterval(() => {
        if (!tipOwner?.isConnected || tipOwner.offsetParent === null) hideTip();
    }, 200);
}
export function tooltip(el: HTMLElement, text: string|(() => string | null)) {
    const value = () => typeof text === 'function' ? text() : text;
    if (typeof text === 'string' && !el.hasAttribute('aria-label') && /^[\ue000-\uf8ff\s]*$/.test(el.textContent ?? ''))
        el.setAttribute('aria-label', text);
    el.addEventListener('mouseenter', e => {
        clearTimeout(tipTimer);
        tipTimer = window.setTimeout(() => showTip(el, value(), e.clientX, e.clientY - 4, e.clientY + 20), 400);
    });
    el.addEventListener('focus', () => {
        if (!el.matches(':focus-visible')) return;
        clearTimeout(tipTimer);
        tipTimer = window.setTimeout(() => {
            const r = el.getBoundingClientRect();
            showTip(el, value(), r.left, r.top - 6, r.bottom + 6);
        }, 400);
    });
    for (const name of ['mouseleave', 'mousedown', 'blur']) el.addEventListener(name, hideTip);
}
