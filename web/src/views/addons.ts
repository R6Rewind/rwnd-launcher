import {messageOf} from '../bridge';
import {KeyCapture, Segmented, settingRow, settingRule, Toggle} from '../controls';
import {h, show} from '../dom';
import {shell, type Tracker} from '../shell';

interface Addon {
    name: string;
    line: string;
    season: string;
    picture: string;
    rows: HTMLElement[];
    onSwitch: (on: boolean) => void;
}
function addonCard(addon: Addon) {
    const toggle = new Toggle(addon.onSwitch);
    toggle.el.setAttribute('aria-label', addon.name);
    const words =
        h('div.addon-words', h('div.addon-title', h('div.strong', addon.name), h('span.chip', h('span', addon.season))),
          h('div.body', addon.line));
    words.addEventListener('click', () => toggle.el.click());
    const settings = h('div.addon-settings', ...addon.rows.flatMap(row => [settingRule(), row]), settingRule(),
                       h('div.body.addon-note', 'Changes count from the next Play.'));
    const el =
        h('div.glass.addon',
          h('div.addon-top', h('div', words, toggle.el), h('img', {src : addon.picture, alt : '', draggable : false})),
          settings);
    return {
        el,
        set on(on: boolean) {
            toggle.checked = on;
            show(settings, on);
            el.classList.toggle('on', on);
        }
    };
}

const SIZES: [ number, string ][] = [ 80, 90, 100, 110, 125 ].map(n => [n, n + '%']);

export interface AddonsPage {
    readonly el: HTMLElement;
    render(): void;
    dispose(): void;
}
export function addonsPage(tracker: () => Tracker,
                           save: (change: Partial<Record<keyof Tracker, unknown>>) => Promise<void>): AddonsPage {
    const change = async (what: Partial<Record<keyof Tracker, unknown>>) => {
        try {
            await save(what);
        } catch (e) {
            shell.showToast(messageOf(e));
        }
        render();
    };
    const key = new KeyCapture({
        label : 'Key',
        hint : () => 'Shows the table in a match.',
        fallback : () => tracker().defaultKey,
        current : () => tracker().key,
        save : k => save({key : k})
    });
    const openLine = h('div.body');
    const open = new Segmented<string>('Open with', [ [ 'press', 'Press' ], [ 'hold', 'Hold' ] ],
                                       v => { void change({hold : v === 'hold'}); });
    const size = new Segmented<number>('Size', SIZES, v => { void change({size : v}); });
    const tip = new Toggle(on => { void change({tip : on}); });
    const card = addonCard({
        name : 'Stats tracker',
        line : 'Season stats of everyone in your match.',
        season : 'White Noise',
        picture : 'addons/stats-tracker.png',
        rows : [
            settingRow('Key', key.hint, key.el), settingRow('Open with', openLine, open.el),
            settingRow('Size', 'How big the table is.', size.el),
            settingRow('Tip at match start', 'Shows your key for a moment.', tip.el)
        ],
        onSwitch : on => { void change({on}); },
    });
    function render() {
        const t = tracker();
        card.on = t.on;
        open.value = t.hold ? 'hold' : 'press';
        openLine.textContent = t.hold ? 'Hold the key. Let go to close.' : 'Press to open. Press again to close.';
        size.value = t.size;
        tip.checked = t.tip;
        key.show();
    }
    return {el : h('div.page.scroll.hidden', h('div.addons', card.el)), render, dispose : () => key.dispose()};
}
