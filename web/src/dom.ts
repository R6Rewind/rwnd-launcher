export type Child = Node|string|null|undefined|false|Child[];
type Attrs = Record<string, any>;

export function h(spec: string, attrs?: Attrs|Child, ...children: Child[]): HTMLElement {
    const [tag, ...classes] = spec.split('.');
    const el = document.createElement(tag || 'div');
    if (classes.length) el.className = classes.join(' ');
    if (attrs !== undefined &&
        (attrs === null || typeof attrs !== 'object' || attrs instanceof Node || Array.isArray(attrs))) {
        children.unshift(attrs as Child);
        attrs = undefined;
    }
    for (const [key, value] of Object.entries((attrs ?? {}) as Attrs)) {
        if (value === undefined || value === null || value === false) continue;
        if (key.startsWith('on') && typeof value === 'function')
            el.addEventListener(key.slice(2).toLowerCase(), value);
        else if (key === 'style' && typeof value === 'object')
            Object.assign(el.style, value);
        else if (key === 'class')
            el.className += (el.className ? ' ' : '') + value;
        else if (key === 'html')
            el.innerHTML = value;
        else if (key === 'text')
            el.textContent = value;
        else if (key in el && typeof value !== 'string')
            (el as any)[key] = value;
        else
            el.setAttribute(key, value === true ? '' : String(value));
    }
    append(el, children);
    return el;
}

export function append(el: Element, children: Child[]) {
    for (const child of (children as any[]).flat(Infinity) as Child[]) {
        if (child === null || child === undefined || child === false) continue;
        el.append(typeof child === 'string' ? document.createTextNode(child) : child as Node);
    }
}

export function svg(markup: string): Element {
    const t = document.createElement('template');
    t.innerHTML = markup.trim();
    return t.content.firstElementChild!;
}

export const show = (el: Element, visible: boolean) => { el.classList.toggle('hidden', !visible);};
export const icon = (glyph: string, cls = '') => h('span.icon' + (cls ? '.' + cls : ''), glyph);

export const tracked = (text: string) => [...text].map(c => c === ' ' ? ' ' : c).join(' ');

interface Modal {
    el: HTMLElement;
    escape: (() => void)|null;
    back: HTMLElement|null
}
const modals: Modal[] = [];
const FOCUSABLE = 'button:not(:disabled), input:not(:disabled), select:not(:disabled), summary, [tabindex="0"]';
export const focusables = (root: HTMLElement) => [...root.querySelectorAll<HTMLElement>(FOCUSABLE)].filter(
    e => e.offsetParent !== null && e.tabIndex >= 0);
const topModal = () => {
    while (modals.length &&
           (!modals[modals.length - 1].el.isConnected || modals[modals.length - 1].el.classList.contains('hidden')))
        modals.pop();
    return modals[modals.length - 1] ?? null;
};
export const modalOpen = () => topModal() !== null;
export function openModal(el: HTMLElement, escape: (() => void)|null) {
    const at = modals.findIndex(m => m.el === el);
    const back = at >= 0 ? modals[at].back : document.activeElement as HTMLElement | null;
    if (at >= 0) modals.splice(at, 1);
    modals.push({el, escape, back : back && back !== document.body ? back : null});
}
export function closeModal(el: HTMLElement) {
    const at = modals.findIndex(m => m.el === el);
    if (at < 0) return;
    const [modal] = modals.splice(at, 1);
    if (modal.back?.isConnected && modal.back.offsetParent !== null) modal.back.focus({preventScroll : true});
}
document.addEventListener('keydown', e => {
    if (e.key !== 'Escape' && e.key !== 'Tab') return;
    const modal = topModal();
    if (!modal) return;
    if (e.key === 'Escape') {
        e.preventDefault();
        e.stopPropagation();
        modal.escape?.();
        return;
    }
    const list = focusables(modal.el);
    if (list.length === 0) {
        e.preventDefault();
        return;
    }
    const now = document.activeElement as HTMLElement, first = list[0], last = list[list.length - 1];
    if (!modal.el.contains(now)) {
        e.preventDefault();
        (e.shiftKey ? last : first).focus();
    } else if (e.shiftKey && now === first) {
        e.preventDefault();
        last.focus();
    } else if (!e.shiftKey && now === last) {
        e.preventDefault();
        first.focus();
    }
}, true);

export function textCut(el: HTMLElement): boolean {
    const text = document.createRange();
    text.selectNodeContents(el);
    return text.getBoundingClientRect().width > el.getBoundingClientRect().width + 0.02;
}

export const sleep = (ms: number) => new Promise<void>(resolve => setTimeout(resolve, ms));

export const $ = <T extends HTMLElement = HTMLElement>(selector: string, root: ParentNode = document) =>
    root.querySelector(selector) as T;

export function focusVisual(el: HTMLElement) {
    for (const other of document.querySelectorAll('.focused')) other.classList.remove('focused');
    el.focus();
    el.classList.add('focused');
}
document.addEventListener('focusin', e => {
    for (const other of document.querySelectorAll('.focused'))
        if (other !== e.target) other.classList.remove('focused');
});
document.addEventListener('mousedown', () => {
    for (const other of document.querySelectorAll('.focused')) other.classList.remove('focused');
});
