import {rpc, kindOf} from '../bridge';
import {h, icon, show, tracked} from '../dom';
import {avatar} from '../controls';

export interface LadderRow {
    position: number;
    playerId: string;
    displayName: string;
    avatarUrl: string|null;
    level: number|null;
    rating: number;
    wins: number;
    losses: number;
    rank: string;
    kills: number|null;
    deaths: number|null;
}
export interface Ladder {
    season: string;
    ladder: string;
    items: LadderRow[];
    loading?: boolean;
}

const SL_LADDER: [ string, number ][] = [
    [ 'Copper V', 0 ],      [ 'Copper IV', 1200 ], [ 'Copper III', 1300 ],   [ 'Copper II', 1400 ],
    [ 'Copper I', 1500 ],   [ 'Bronze V', 1600 ],  [ 'Bronze IV', 1700 ],    [ 'Bronze III', 1800 ],
    [ 'Bronze II', 1900 ],  [ 'Bronze I', 2000 ],  [ 'Silver V', 2100 ],     [ 'Silver IV', 2200 ],
    [ 'Silver III', 2300 ], [ 'Silver II', 2400 ], [ 'Silver I', 2500 ],     [ 'Gold III', 2600 ],
    [ 'Gold II', 2800 ],    [ 'Gold I', 3000 ],    [ 'Platinum III', 3200 ], [ 'Platinum II', 3600 ],
    [ 'Platinum I', 4000 ], [ 'Diamond', 4400 ],   [ 'Champions', 5000 ]
];
const PLACEMENT_MATCHES = 10, CHAMPION_MATCHES = 100;

export function rankOf(row: {rank: string; rating : number; wins : number; losses : number}, ladder: string,
                       season: string): string {
    if (ladder || !/^SL/i.test(season)) return row.rank;
    const matches = row.wins + row.losses;
    if (matches < PLACEMENT_MATCHES) return 'Unranked';
    let step = 0;
    for (let i = 0; i < SL_LADDER.length; i++)
        if (row.rating >= SL_LADDER[i][1]) step = i;
    if (step === SL_LADDER.length - 1 && matches < CHAMPION_MATCHES) step--;
    return SL_LADDER[step][0];
}

export function rankBadge(rank: string, size: number, place = 0): HTMLElement {
    const known = SL_LADDER.find(([ name ]) => name.toLowerCase() === rank.trim().toLowerCase());
    const box = h('div.rank-badge.skel', {style : {width : size + 'px', height : size + 'px'}});
    const champ = place > 0 && known?.[0] === 'Champions';
    const img = h('img', {
                    src : champ   ? 'ranks/champions-place.png'
                          : known ? `ranks/${known[0].toLowerCase().replace(/ /g, '-')}.png`
                                  : 'ranks/unranked.png',
                    alt : '',
                    draggable : false
                }) as HTMLImageElement;
    img.onload = () => box.classList.remove('skel');
    img.onerror = () => {
        box.classList.remove('skel');
        img.remove();
    };
    box.append(img);
    if (champ)
        box.append(h(
            'span.rank-place',
            {style : {fontSize : Math.max(7, Math.round(size * (place > 99  ? 0.13
                                                                : place > 9 ? 0.17
                                                                            : 0.21))) +
                                     'px'}},
            String(place)));
    return box;
}

export function championPlace(row: LadderRow&{rank : string}, rows: (LadderRow&{rank : string})[]): number {
    if (row.rank !== 'Champions' || row.position < 1) return 0;
    const above = rows.filter(r => r.position >= 1 && r.position < row.position);
    if (above.length !== row.position - 1) return 0;
    return 1 + above.filter(r => r.rank === 'Champions').length;
}
export const rankLabel = (rank: string, place: number) =>
    rank === 'Champions' && place > 0 ? 'Champions ' + place : rank;

export const skel = (width: string, height: number, radius = 6) =>
    h('div.skel', {style : {width, height : height + 'px', borderRadius : radius + 'px'}});

const kd = (r: LadderRow) => r.kills === null || r.deaths === null ? '-'
                             : r.deaths === 0                      ? String(r.kills)
                                                                   : (r.kills / r.deaths).toFixed(2);
const winRate = (r: LadderRow) => r.wins + r.losses === 0 ? '-' : Math.round(100 * r.wins / (r.wins + r.losses)) + '%';
export const ratingText = (rating: number) => Math.round(rating).toLocaleString('en-US');

export function seasonLabel(season: string): string {
    const sl = /^SL(\d+)$/i.exec(season);
    return sl ? 'S' + (Number(sl[1]) + 1) : season === 'S1' ? 'BETA' : season === '1' ? 'S1' : season;
}

let cached: {at: number; ladder : Ladder}|null = null;
export function forgetLadder() { cached = null; }
export async function loadLadder(force = false): Promise<Ladder> {
    if (!force && cached && Date.now() - cached.at < 60_000) return cached.ladder;
    const ladder = await rpc<Ladder>('leaderboard.top', {});
    if (!ladder.loading) cached = {at : Date.now(), ladder};
    return ladder;
}

export async function findRow(playerId: string,
                              name: string): Promise<{row : LadderRow | null; ladder : Ladder; place : number}> {
    const top = await loadLadder();
    if (top.loading || !Array.isArray(top.items)) return {row : null, ladder : top, place : 0};
    const ranked = (l: Ladder) => l.items.map(r => ({...r, rank : rankOf(r, l.ladder, l.season)}));
    const topRows = ranked(top);
    const place = (row: LadderRow|null, ladder: Ladder) => {
        if (!row) return 0;
        const mine = {...row, rank : rankOf(row, ladder.ladder, ladder.season)};
        return championPlace(mine, topRows);
    };
    const mine = top.items.find(r => r.playerId === playerId) ?? null;
    if (mine || top.loading || !name.trim()) return {row : mine, ladder : top, place : place(mine, top)};
    const found = await rpc<Ladder>('leaderboard.top', {search : name});
    const row = found.items.find(r => r.playerId === playerId) ?? null;
    return {row, ladder : found, place : place(row, found)};
}

export interface LeaderboardPage {
    el: HTMLElement;
    shown(visible: boolean): void;
    showSample(ladder: Ladder): void;
}

export function leaderboardPage(openWebsite: (path: string) => void, me: () => string | null): LeaderboardPage {
    const chip = h('div.chip.lb-chip', h('span', 'S2'));
    const full =
        h('button.link', {type : 'button'}, h('span', 'Full leaderboard'), icon('', 'chev')) as HTMLButtonElement;
    full.onclick = () => openWebsite('leaderboard');
    const podium = h('div.lb-podium');
    const table = h('div.glass.lb-table');
    const message = h('div.body.note.hidden');
    const el = h('div.page.scroll.hidden', h('div.lb-head', h('div.title', 'Top 30'), chip, h('div.spacer'), full),
                 podium, table, message);
    let visible = false, loadedAt = 0, loading = false;

    function skeleton() {
        podium.replaceChildren(...[0, 1, 2].map(
            i => h('div.glass.lb-card' + (i === 0 ? '.first' : ''), skel('28px', 22),
                   h('div.lb-card-mid', skel('56px', 56, 28), h('div.lb-card-who', skel('70%', 18), skel('45%', 14))),
                   skel('100%', 40, 10))));
        table.replaceChildren(
            header(), ...Array.from({length : 8},
                                    () => h('div.lb-row', skel('22px', 16),
                                            h('div.lb-player', skel('30px', 30, 15), skel('120px', 16)),
                                            h('div.lb-rank', skel('32px', 32, 6), skel('70px', 14)), skel('44px', 16),
                                            skel('48px', 16), skel('36px', 16), skel('36px', 16))));
        show(table, true);
        show(message, false);
    }
    const header = () =>
        h('div.lb-row.lb-header',
          ...['#', 'PLAYER', 'RANK', 'RATING', 'W-L', 'WIN', 'K/D'].map(t => h('span.eyebrow', tracked(t))));

    function render(data: Ladder) {
        const rows = data.items.slice(0, 30).map(r => ({...r, rank : rankOf(r, data.ladder, data.season)}));
        const places = rows.map(r => championPlace(r, rows));
        chip.firstElementChild!.textContent = data.season ? seasonLabel(data.season) : 'S2';
        if (rows.length === 0) {
            podium.replaceChildren();
            show(table, false);
            message.textContent = 'No ranked players yet.';
            show(message, true);
            return;
        }
        show(message, false);
        const mine = me();
        podium.replaceChildren(...rows.slice(0, 3).map((r, i) => {
            const card = h('div.glass.lb-card' + (i === 0 ? '.first' : ''), h('div.lb-pos', '#' + r.position),
                           h('div.lb-card-mid', avatar(56, r.displayName, r.avatarUrl),
                             h('div.lb-card-who', h('div.strong.nowrap', r.displayName),
                               h('div.body.nowrap', r.level !== null ? 'Level ' + r.level : ''))),
                           h('div.lb-card-rank', rankBadge(r.rank, 60, places[i]),
                             h('div', h('div.strong.nowrap', rankLabel(r.rank, places[i])),
                               h('div.body', ratingText(r.rating) + ' · ' + r.wins + '-' + r.losses))));
            card.classList.toggle('me', r.playerId === mine);
            return card;
        }));
        table.replaceChildren(header(), ...rows.slice(3).map((r, j) => {
            const row =
                h('div.lb-row', h('span.lb-num', String(r.position)),
                  h('div.lb-player', avatar(30, r.displayName, r.avatarUrl), h('span.strong.nowrap', r.displayName)),
                  h('div.lb-rank', rankBadge(r.rank, 32, places[j + 3]),
                    h('span.body.nowrap', rankLabel(r.rank, places[j + 3]))),
                  h('span.strong', ratingText(r.rating)), h('span.body', r.wins + '-' + r.losses),
                  h('span.body', winRate(r)), h('span.body', kd(r)));
            row.classList.toggle('me', r.playerId === mine);
            return row;
        }));
        show(table, rows.length > 3);
    }

    async function load() {
        if (loading || (loadedAt && Date.now() - loadedAt < 60_000)) return;
        loading = true;
        if (!loadedAt) skeleton();
        try {
            const data = await loadLadder();
            if (data.loading) return;
            loadedAt = Date.now();
            render(data);
        } catch (e) {
            if (kindOf(e) === 'canceled') return;
            if (!loadedAt) {
                podium.replaceChildren();
                show(table, false);
                message.textContent = 'The leaderboard is unavailable right now.';
                show(message, true);
            }
        } finally {
            loading = false;
        }
    }

    return {
        el,
        shown(v) {
            visible = v;
            if (visible) void load();
        },
        showSample(ladder) {
            loadedAt = Date.now();
            render(ladder);
        },
    };
}
