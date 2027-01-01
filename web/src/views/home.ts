import {on, rpc, isCanceled, kindOf, messageOf, RpcError} from '../bridge';
import {closeModal, h, icon, modalOpen, openModal, show, svg, tracked, textCut} from '../dom';
import {rBlock} from '../brand';
import {AmbientBackdrop, MediaBackdrop, Snow} from '../backdrop';
import {
    avatar,
    CheckBox,
    KeyCapture,
    Progress,
    settingRow as setting,
    settingRule as rule,
    stateCard,
    textBox,
    Toggle,
    tooltip
} from '../controls';
import {
    shell,
    gameOf,
    PARA_BELLUM,
    seasonParam,
    TRACKER_OFF,
    type Account,
    type GameTarget,
    type Release,
    type Snapshot,
    type View
} from '../shell';
import {outbreakDialog, type SteamSignIn} from './outbreak';
import {SIZE_INFO, parseSize, sizeView, type SizeView} from './sizePage';
import {messagesView, type ChatMessage, type ChatState} from './messages';
import {confirmDialog} from './dialogs';
import {uninstallPicker, type UninstallList} from './uninstallPick';
import {openLegal} from './legal';
import {addonsPage} from './addons';
import {
    findRow,
    isClassic,
    leaderboardPage,
    rankBadge,
    rankOf,
    ratingText,
    seasonLabel,
    skel,
    type Ladder,
    type LadderRow,
    type LadderSeason
} from './leaderboard';

const REPAIR_MESSAGE = 'Game files need a repair.';
const SMART_APP_CONTROL_MESSAGE = 'Windows Smart App Control is blocking RWND. Turn it off to play.';
const CLOCK_MESSAGE = 'Your PC clock is off. Open Date & time and press Sync now, then play again.';
const SETTINGS_BLOCKED_MESSAGE = 'Windows blocked RWND from changing your game settings.';
const RUNTIME_MESSAGES = new Map < string, {
    runtime: string;
    label: string
}
> ([
    [
        'Windows is missing DirectX files the game needs. Install them, then press Play.',
        {runtime : 'directx', label : 'Get DirectX'}
    ],
    [
        'Windows is missing Visual C++ files the game needs. Install them, then press Play.',
        {runtime : 'vcredist', label : 'Get Visual C++'}
    ],
    [
        'Windows is missing Visual C++ 2012 files the game needs. Install the x64 version, then press Play.',
        {runtime : 'vcredist2012', label : 'Get Visual C++ 2012'}
    ],
    [
        'Windows is missing Visual C++ 2010 files the game needs. Install the x64 version, then press Play.',
        {runtime : 'vcredist2010', label : 'Get Visual C++ 2010'}
    ],
]);
const RUNTIME_OTHER_MESSAGE = 'Windows is missing a file the game needs.';

export interface RecentMatch {
    map: string;
    outcome: string;
    playlist: string;
    kills: number;
    deaths: number;
    ratingBefore: number|null;
    ratingAfter: number|null;
    rolledBack: boolean;
    endedAt: string;
}
export interface HomeExtras {
    matches: RecentMatch[]|null;
}

export interface Profile {
    id: string;
    displayName: string;
    avatarUrl: string|null;
    role: string;
    rating: {season: string; rating : number; deviation : number; wins : number; losses : number; rank : string};
    progression: {level: number; experience : number}|null;
    wallet: {renown: number; credits : number}|null;
}
export interface Announcement {
    id: string;
    title: string;
    body: string;
    category: string;
    banner: boolean;
    severity: string;
    publishAt: string;
    publishDate: string;
    publishTicks: number;
}
export interface Person {
    username: string;
    avatarUrl: string|null;
    online: boolean;
}
export interface FriendLink {
    person: Person|null;
    direction: string;
}
export interface FriendList {
    friends: FriendLink[];
    requests: FriendLink[];
    blocked?: {username: string; avatarUrl : string | null}[];
}
export interface MatchPresence {
    map: string;
    playlist: string;
    round: number|null;
    totalRounds: number|null;
    score: number|null;
    kills: number;
    deaths: number;
}
export interface PresencePlayer {
    displayName: string;
    avatarUrl: string|null;
    activity: string;
    match: MatchPresence|null;
}
export interface PresenceFeed {
    onlinePlayers: number;
    players: PresencePlayer[];
}
export interface ServerChoice {
    available: boolean;
    regions?: {id: string; name : string}[];
    allowed?: string[];
}
const REGION_NAMES: Record<string, string> = {
    na : 'North America',
    eu : 'Europe',
    oce : 'Oceania'
};

export interface SeasonEntry {
    id: string;
    name: string;
    code: string;
    current: boolean;
    access: boolean;
    installed: boolean;
    version: string|null;
    canInstall: boolean;
    open?: boolean;
    ended?: boolean;
}

const PB_ID = 'parabellum', SL_ID = 'shadowlegacy', PB_RAN = 'Nov 2026';
const SL_RAN = 'Dec 2026';
const ranOf = (s: {id: string; current : boolean}) => s.id === PB_ID || s.current ? PB_RAN
                                                      : s.id === SL_ID            ? SL_RAN
                                                                                  : '';
const CURRENT_SEASON: SeasonEntry = {
    id : PB_ID,
    name : 'Para Bellum',
    code : 'Y3S2',
    current : true,
    access : true,
    installed : true,
    version : null,
    canInstall : false,
    ended : true
};
const SL_SEASON: SeasonEntry = {
    id : SL_ID,
    name : 'Shadow Legacy',
    code : 'Y5S3',
    current : false,
    access : true,
    installed : false,
    version : null,
    canInstall : true,
    open : true
};
const isPb = (s: SeasonEntry) => s.id === PB_ID || s.current;

const WN_ID = 'whitenoise';
const WN_SEASON: SeasonEntry = {
    id : WN_ID,
    name : 'White Noise',
    code : 'Y2S4',
    current : false,
    access : false,
    installed : false,
    version : null,
    canInstall : true
};
const GLYPH_DOWNLOAD = '\uE896', GLYPH_LOCK = '\uE72E', GLYPH_SIGN_IN = '\uE77B', GLYPH_PLAY = '\uE768',
      GLYPH_DELETE = '\uE74D';
const GLYPH_INFO = '\uE946', GLYPH_WARNING = '\uE7BA', GLYPH_CLOSE = '\uE8BB', GLYPH_CHEVRON = '\uE76C';
interface Motd {
    id: string;
    text: string;
    tone: 'info'|'warning';
    link: string|null;
}

const MOTD_SEEN = 'rwnd.motd.seen';
const motdSeenBefore = (() => {
    try {
        return localStorage.getItem(MOTD_SEEN) ?? '';
    } catch {
        return '';
    }
})();

const stored = (key: string) => {
    try {
        return localStorage.getItem(key);
    } catch {
        return null;
    }
};
const store = (key: string, value: string) => {
    try {
        localStorage.setItem(key, value);
    } catch {
    }
};
const LAST_PLAYED = 'rwnd.season.played';
const SEASON_SEEN = 'rwnd.season.seen';
const WN_OPEN_FOR = 'rwnd.season.open.whitenoise';
const wnOpenFor = (): string[] => {
    try {
        const ids = JSON.parse(stored(WN_OPEN_FOR) ?? '[]');
        return Array.isArray(ids) ? ids : [];
    } catch {
        return [];
    }
};
const wnWasOpen = (id: string|null) => !!id && wnOpenFor().includes(id);
function rememberWnOpen(id: string, open: boolean) {
    if (wnWasOpen(id) !== open)
        store(WN_OPEN_FOR, JSON.stringify([...wnOpenFor().filter(x => x !== id), ...(open ? [ id ] : []) ].slice(-16)));
}

export interface HomeView extends View {
    showSample(profile: Profile, news: Announcement[], friends: FriendList, presence: PresenceFeed): void;
    openAccountMenu(): Promise<void>;
    openSettings(): void;
    openAddons(): void;
    previewOutbreakSteam(): void;
    previewOutbreakProgress(): void;
    previewGear(hover: boolean): void;
    previewGearMenu(): void;
    previewSize(): SizeView;
    previewServersOpen(): void;
    previewVote(title: string, question: string|null): void;
    previewGraphics(): void;
    previewUninstall(list: UninstallList, ticked: string[], confirm: boolean): void;
    previewLaunchProgress(title: string, detail: string): void;
    previewMessages(state: ChatState, open: string, history: ChatMessage[], draft?: string): void;
    previewSeason(id: string): void;
    previewPbFiles(bytes: number): void;
    previewSeasonFullGear(): void;
    previewLeaderboard(ladder: Ladder|null): void;
    previewSkeletons(): void;
    previewExtras(extras: HomeExtras): void;
    previewMotd(motd: Motd): void;
    previewBlockedOpen(): void;
    previewAccount(change: Partial<Account>, stopArmed?: boolean): void;
    previewNews(state: 'sample'|'empty'|'error'): void;
    previewSearch(text: string, results: Person[]): void;
    previewSocialTab(online: boolean, requestsOpen?: boolean): void;
    previewGearInvalid(): void;
    previewUninstallGame(name: string, text: string): void;
    previewLeaderboardError(): void;
    previewMessagesPage(): void;
    ready: Promise<void>;
}

const colors = {
    good : 'var(--good)',
    accent : 'var(--accent)',
    dim : 'var(--dim)',
    muted : 'var(--muted)'
};

export function homeView(openSettingsFirst: boolean): HomeView {
    const media = new MediaBackdrop(18);
    const snow = new Snow();
    const ambient = new AmbientBackdrop(media);
    let snapshot: Snapshot|null = null;
    let profileShown: string|null = null;
    let friends: FriendList|null = null;
    let friendsNote: string|null = null;
    let presence: PresenceFeed|null = null;
    let searchResults: Person[]|null = null;
    let searchedFor = '';
    let searchNote: string|null = null;
    let stopArmed = false;
    let disarmTimer = 0, searchTimer = 0;
    let disposed = false;
    const selected = () => snapshot?.selected ?? null;
    const needsOutbreak = () => false;
    let outbreakCall: {cancel(): void}|null = null;
    let outbreakPercent: number|null = null;
    let outbreakAutoTried = false;
    const selectedAccount = () => snapshot?.accounts.find(a => a.playerId === snapshot?.selected) ?? null;

    const accountAvatarHost = h('div');
    const markSmall = h('div.mark');
    markSmall.append(svg(rBlock()));
    const brandSub = h('div.sub', '\u00a0');
    const switcher = h('button.row-button.switcher.no-drag', {type : 'button'}, markSmall,
                       h('div.brand', h('div.rwnd', 'RWND'), brandSub),
                       h('div', {style : {display : 'flex', alignItems : 'center'}}, accountAvatarHost,
                         h('div.chevrons', icon(''), icon('')))) as HTMLButtonElement;
    tooltip(switcher, () => (snapshot?.accountLimit ?? 1) > 1 ? 'Switch account' : 'Account');

    const nav = (glyph: string, label: string) =>
        h('button.nav-item', {type : 'button'}, icon(glyph), h('span.label', label)) as HTMLButtonElement;
    const navHome = nav('', 'Home'), navNews = nav('', 'News'), navLeaderboard = nav('', 'Leaderboard'),
          navAddons = nav('\uEA86', 'Addons'), navSettings = nav('', 'Settings');
    const messages = messagesView(() => {
        if (friends) renderSocial();
    });
    const navMessages = nav('\uE8BD', 'Messages');
    navMessages.append(messages.badge);
    const seasonList = h('div.season-list');
    const seasonsSection = h('div', h('div.separator', {style : {margin : '8px 4px 14px'}}),
                             h('div.accounts-head', h('div.body', 'Seasons')), seasonList);
    const devAccountList = h('div.account-list');
    const devAddAccount = h('button.chrome-button.small', {type : 'button'}, '\uE710') as HTMLButtonElement;
    tooltip(devAddAccount, 'Add an account');
    const devAccountsSection = h('div.dev-section.hidden', h('div.separator', {style : {margin : '10px 4px 14px'}}),
                                 h('div.accounts-head', h('div.body', 'Accounts'), devAddAccount),
                                 h('div.dev-accounts.scroll', devAccountList));
    const left = h('div.left', h('div.sheen'),
                   h('div.left-dock', switcher, h('div.separator', {style : {margin : '10px 4px 12px'}}),
                     h('div', navHome, navNews, navMessages, navLeaderboard, navAddons, navSettings), seasonsSection,
                     devAccountsSection, h('div.version-label.body', 'RWND v' + shell.info.version)));

    const tabGeneral = h('button.tab', {type : 'button'}, h('span', 'General'), h('div.bar')) as HTMLButtonElement;
    const tabNews = h('button.tab', {type : 'button'}, h('span', 'News'), h('div.bar')) as HTMLButtonElement;
    const tabBar = h('div.tabbar.no-drag', tabGeneral, tabNews);
    const settingsHeading = h('div.title.settings-heading.hidden', 'Settings');

    const featureMark = h('div.badge');
    featureMark.append(svg(rBlock()));
    const featureOnline = h('span.strong');
    const featureFaces = h('div.faces');
    const featureFriends = h('div.online.hidden', icon('\uE716'), featureOnline, featureFaces);
    const playIcon = icon('');
    const playLabel = h('span', tracked('PLAY'));
    const playButton = h('button.btn.primary.play', {type : 'button'}, playIcon, playLabel) as HTMLButtonElement;
    const launchTitle = h('div.strong');
    const launchProgress = new Progress();
    show(launchProgress.el, false);
    const launchDetail = h('div.body');
    const pbUninstall =
        h('button.btn.glass.danger.hidden', {type : 'button', style : {height : '44px', marginLeft : '10px'}},
          icon(GLYPH_DELETE), h('span', 'Uninstall')) as HTMLButtonElement;
    const gearButton = h('button.btn.play-gear', {type : 'button'}, icon('')) as HTMLButtonElement;
    tooltip(gearButton, 'Game files');
    const outbreakText = h('span');
    const outbreakGet = h('button.link', {type : 'button', style : {fontSize : '14px', marginLeft : '8px'}}, 'Get') as
                        HTMLButtonElement;
    const outbreakLine = h('div.ob-line.hidden', icon(''), outbreakText, outbreakGet);
    const serversValue = h('span.servers-value', 'Global');
    const serversButton =
        h('button.servers-box', {type : 'button'}, serversValue, icon('\uE70D', 'servers-chev')) as HTMLButtonElement;
    const serversList = h('div.servers-list.glass-strong.hidden');
    const servers = h('div.servers.hidden', h('span.eyebrow', tracked('SERVERS')), serversButton, serversList);
    const heroTitle = h('div.display', '\u00a0');
    const heroTagline = h('div.body.tagline', 'Queue Quick Play and Ranked on RWND.');
    const motdText = h('div.motd-text.nowrap');
    const motdIcon = icon(GLYPH_INFO, 'motd-icon');
    const motdLink =
        h('button.link.hidden', {type : 'button'}, h('span', 'More'), icon(GLYPH_CHEVRON, 'chev')) as HTMLButtonElement;
    const motdClose = h('button.chrome-button.small', {type : 'button'}, GLYPH_CLOSE) as HTMLButtonElement;
    tooltip(motdClose, 'Hide');
    tooltip(motdText, () => motd?.text ?? null);
    const motdBar = h('div.glass.motd.hidden', motdIcon, motdText, motdLink, motdClose);
    const featured = h('div.featured', h('div.shadow'), h('div.clip', media.el, snow.el), h('div.fade-x'),
                       h('div.fade-y'), h('div.edge-line'), featureMark, featureFriends,
                       h('div.hero', heroTitle, heroTagline,
                         h('div.play-row', h('div.play-group', playButton, gearButton, pbUninstall),
                           h('div.launch-info', launchTitle, launchProgress.el, launchDetail, outbreakLine))),
                       servers);

    const seasonTitle = h('div.title', 'Your season');
    const seasonChipText = h('span');
    const seasonChip = h('div.chip.hidden', seasonChipText);
    const leaderboardLink =
        h('button.link', {type : 'button'}, h('span', 'Leaderboard'), icon('', 'chev')) as HTMLButtonElement;
    const stat = (label: string) => {
        const value = h('div.title', '-'), sub = h('div.body');
        return {card : h('div.glass.stat', h('div.eyebrow', tracked(label)), value, sub), value, sub};
    };
    const rank = stat('RANK'), rating = stat('RATING'), record = stat('RECORD'), kd = stat('K/D'),
          level = stat('LEVEL');
    const seasonFace = h('div.season-face');
    const recentChev = icon('\uE70D', 'chev');
    const recentButton = h('button.link.recent-button.hidden', {type : 'button'}, h('span', 'Recent matches'),
                           recentChev) as HTMLButtonElement;
    let recentOpen = false, recentChosen = false;
    const recentList = h('div.glass.recent.hidden');
    const openRecent = (open: boolean, byHand: boolean) => {
        recentOpen = open;
        recentButton.classList.toggle('open', open);
        recentButton.setAttribute('aria-expanded', String(open));
        show(recentList, open && recentList.childElementCount > 0);
        generalPage.classList.toggle('no-bar', !open || !byHand);
        if (!open) generalPage.scrollTop = 0;
    };
    recentButton.onclick = () => {
        recentChosen = true;
        openRecent(!recentOpen, true);
    };
    const fitRecent = () => {
        const rows = recentList.childElementCount;
        if (recentChosen || !rows || !generalPage.clientHeight) return;
        const used =
            statsRow.getBoundingClientRect().bottom - generalPage.getBoundingClientRect().top + generalPage.scrollTop;
        openRecent(used + 12 + rows * 41 + 14 + 24 <= generalPage.clientHeight, false);
    };
    rank.value.classList.add('nowrap');
    const rankIconHost = h('div.rank-icon');
    rank.card.classList.add('rank-card');
    rank.card.append(rankIconHost);
    const fitText = (el: HTMLElement, min: number) => {
        el.style.fontSize = '';
        let size = parseFloat(getComputedStyle(el).fontSize);
        while (textCut(el) && size > min) {
            size -= 0.5;
            el.style.fontSize = size + 'px';
        }
    };
    const fitRank = () => {
        if (rank.card.isConnected) {
            fitText(rank.value, 11);
            fitText(rank.sub, 9);
            for (const s of [rating, record, kd, level]) fitText(s.sub, 10);
        }
    };
    new ResizeObserver(fitRank).observe(rank.card);
    const statsRow = h('div.stats', rank.card, rating.card, record.card, kd.card, level.card);
    const generalPage =
        h('div.page.scroll.no-bar', motdBar, featured,
          h('div.season-head', seasonFace, seasonTitle, seasonChip, h('div.spacer'), recentButton, leaderboardLink),
          statsRow, recentList);
    new ResizeObserver(fitRecent).observe(generalPage);
    const newsList = h('div.news-list');
    const newsPage = h('div.page.scroll.hidden', newsList);

    const instancesText = h('div.body.nowrap.path-line');
    tooltip(instancesText, () => instancesText.textContent);
    const verifyHint = h('div.body');
    const messageToggle = new Toggle(() => saveToggles());
    const vulkanToggle = new Toggle(on => { void saveVulkan(on); });
    const friendToggle = new Toggle(() => saveToggles()), updateToggle = new Toggle(() => saveToggles()),
          trayToggle = new Toggle(() => saveToggles());
    const startupToggle = new Toggle(v => setStartup(v));
    const mouse = textBox('0.02', {maxLength : 10});
    mouse.box.classList.add('mouse-box');
    const mouseHint = h('div.body', 'Default 0.02');
    const mouseReset =
        h('button.btn.glass', {type : 'button', style : {marginLeft : '8px'}}, icon('\uE72C')) as HTMLButtonElement;
    tooltip(mouseReset, 'Back to 0.02');
    (mouseReset.firstElementChild as HTMLElement).style.margin = '0';
    const fpsToggle = new Toggle(on => setFps(on));
    const fps = textBox('144', {maxLength : 4});
    fps.box.classList.add('fps-box');
    const fpsHint = h('div.body', 'Off');
    const selectBox = () => {
        const select = h('select') as HTMLSelectElement;
        return {box : h('div.textbox.select-box', select), select};
    };
    const windowModeBox = selectBox(), resolutionBox = selectBox();
    const overlayKey = new KeyCapture({
        label : 'Overlay key',
        hint : () => 'Opens the in-game overlay.',
        fallback : () => 'Shift+F2',
        current : () => snapshot?.prefs.overlayKey ?? 'Shift+F2',
        save : async key => { snapshot = await rpc<Snapshot>('prefs.update', {overlayKey : key ?? 'Shift+F2'}); }
    });
    const startupText = h('div.body', 'Open RWND quietly in the tray when you sign in to Windows.');
    const versionText = h('div.strong');
    const updateText = h('div.body');
    const updateButton = h('button.btn.glass', {type : 'button'}, 'Check for updates') as HTMLButtonElement;
    const installText = h('div.body.nowrap');
    const uninstallRow = h('div');
    const glassButton = (label: string, glyph?: string) =>
        h('button.btn.glass', {type : 'button'}, glyph ? icon(glyph) : null, h('span', label)) as HTMLButtonElement;
    const openInstances = glassButton('Open'), openInstall = glassButton('Open'), uninstall = glassButton('Uninstall');
    const openTerms = glassButton('Open'), openPrivacy = glassButton('Open');
    openTerms.onclick = () => { void openLegal('terms'); };
    openPrivacy.onclick = () => { void openLegal('privacy'); };
    const verifyGame = glassButton('Verify');
    const uninstallGameDialog = confirmDialog({
        eyebrow : 'GAME FILES',
        glyph : '\uE74D',
        title : 'Uninstall game files?',
        text : '',
        ok : 'Uninstall',
        danger : true
    });
    uninstall.style.color = 'var(--bad)';
    const settingsBlock = (label: string, ...rows: HTMLElement[]) =>
        h('div.settings-block', h('span.eyebrow', tracked(label)), h('div.glass.settings-group', ...rows));
    uninstallRow.append(rule(), setting('Uninstall', 'Pick games or the launcher to remove.', uninstall));
    const settingsPage = h(
        'div.page.scroll.hidden',
        h('div.settings',
          settingsBlock(
              'GAME', setting('Verify game files', verifyHint, verifyGame), rule(),
              setting(
                  'Account game copies',
                  'Each account plays from its own copy. It is linked to your game files, so it takes almost no extra space.',
                  openInstances, instancesText),
              rule(), setting('Overlay key', overlayKey.hint, overlayKey.el)),
          settingsBlock(
              'NOTIFICATIONS',
              setting('Friend requests', 'Show a Windows notification when someone sends you a friend request.',
                      friendToggle.el),
              rule(), setting('Messages', 'Show a Windows notification for new messages.', messageToggle.el), rule(),
              setting('Launcher updates', 'Show a Windows notification when a new launcher version is ready.',
                      updateToggle.el),
              rule(),
              setting('Keep running in the tray',
                      'Closing the window keeps RWND in the notification area so notifications still reach you.',
                      trayToggle.el),
              rule(), setting('Start with Windows', startupText, startupToggle.el)),
          settingsBlock('LAUNCHER', setting(versionText, updateText, updateButton), rule(),
                        setting('Install location', installText, openInstall), uninstallRow),
          settingsBlock('LEGAL', setting('Terms of Service', 'The rules for using RWND.', openTerms), rule(),
                        setting('Privacy Policy', 'What RWND collects and why.', openPrivacy))));
    const messagesPage = messages.page;
    const board = leaderboardPage(path => { void openWebsite(path); }, () => selected(), () => ladderSeason());
    const leaderboardPageEl = board.el;
    const addons = addonsPage(() => snapshot?.prefs.tracker ?? TRACKER_OFF,
                              async tracker => { snapshot = await rpc<Snapshot>('prefs.update', {tracker}); });
    const addonsPageEl = addons.el;
    const center = h('div.center', h('div', {style : {display : 'grid'}}, tabBar, settingsHeading), generalPage,
                     newsPage, settingsPage, messagesPage, leaderboardPageEl, addonsPageEl);
    settingsHeading.style.gridArea = tabBar.style.gridArea = '1 / 1';
    for (const p of [generalPage, newsPage, settingsPage, messagesPage, leaderboardPageEl, addonsPageEl])
        p.style.gridArea = '2 / 1';

    const friendsTab = h('button.tab', {type : 'button'}, h('span', 'Friends'), h('div.bar')) as HTMLButtonElement;
    const onlineTab = h('button.tab', {type : 'button'}, h('span', 'Online now'), h('div.bar')) as HTMLButtonElement;
    const searchInput =
        h('input', {type : 'text', placeholder : 'Search or add players', spellcheck : false, autocomplete : 'off'}) as
        HTMLInputElement;
    const socialList = h('div', {id : 'social-list'});
    const right = h('div.right', h('div.sheen'),
                    h('div.right-dock', h('div.social-tabs', friendsTab, onlineTab),
                      h('div.search', icon(''), searchInput), h('div.social-scroll.scroll', socialList)));

    const menuHeader = h('span.eyebrow', tracked('ACCOUNTS'));
    const menuAccounts = h('div.menu-accounts');
    const addAccountLabel = h('span.strong', 'Add another account');
    const addAccountItem =
        h('button.row-button', {type : 'button'}, h('div.item', icon(''), addAccountLabel)) as HTMLButtonElement;
    (addAccountItem.querySelector('.icon') as HTMLElement).style.color = 'var(--accent)';
    const signOutLabel = h('span.strong');
    const signOutItem =
        h('button.row-button', {type : 'button'}, h('div.item', icon(''), signOutLabel)) as HTMLButtonElement;
    (signOutItem.querySelector('.icon') as HTMLElement).style.color = 'var(--muted)';
    const menu = h('div.menu.glass-strong.hidden', menuHeader, menuAccounts, h('div.sep'), addAccountItem, signOutItem);
    const menuCatcher = h('div.menu-catcher.hidden');

    const vulkanRow = h('div.gear-mouse.hidden',
                        h('div', {style : {flex : '1', minWidth : '0'}}, h('div.strong', 'Vulkan'),
                          h('div.body', 'Use Vulkan in place of DirectX 11.')),
                        vulkanToggle.el);
    const gearItem = (glyph: string, label: string) =>
        h('button.row-button', {type : 'button'}, h('div.item', icon(glyph), h('span.strong', label))) as
        HTMLButtonElement;
    const sizeValue = h('span.body.gear-value');
    const sizeItem = gearItem('\uE7B8', 'Download size');
    sizeItem.firstElementChild!.append(sizeValue);
    const verifyItem = gearItem('\uE90F', 'Verify and repair');
    const openGameItem = gearItem('\uE838', 'Open game folder');
    const changeGameItem = gearItem('', 'Change game folder');
    const moveGameItem = gearItem('\uE8DE', 'Move game');
    const uninstallItem = gearItem('\uE74D', 'Uninstall game files');
    uninstallItem.classList.add('danger-item');
    const gearClose =
        h('button.chrome-button.ob-close', {type : 'button', 'aria-label' : 'Close'}, '\uE8BB') as HTMLButtonElement;
    const gearTitle = h('span.eyebrow.accent', tracked('GAME FILES'));
    const gearMenu = h(
        'div.ob-modal.hidden',
        h('div.ob-dialog.glass-strong.gear-panel', gearClose, gearTitle,
          h('div.gear-body.scroll', sizeItem, h('div.sep'), verifyItem, openGameItem, changeGameItem, moveGameItem,
            uninstallItem, h('div.sep'), h('span.eyebrow', tracked('MOUSE')),
            h('div.gear-mouse',
              h('div', {style : {flex : '1', minWidth : '0'}}, h('div.strong', 'Sensitivity multiplier'), mouseHint),
              mouse.box, mouseReset),
            h('div.sep'), h('span.eyebrow', tracked('DISPLAY')),
            h('div.gear-mouse', h('div', {style : {flex : '1', minWidth : '0'}}, h('div.strong', 'Window mode')),
              windowModeBox.box),
            h('div.gear-mouse', h('div', {style : {flex : '1', minWidth : '0'}}, h('div.strong', 'Resolution')),
              resolutionBox.box),
            h('div.gear-mouse', h('div', {style : {flex : '1', minWidth : '0'}}, h('div.strong', 'FPS limit'), fpsHint),
              fps.box, fpsToggle.el),
            vulkanRow)));
    fpsToggle.el.setAttribute('aria-label', 'FPS limit');
    vulkanToggle.el.setAttribute('aria-label', 'Vulkan');
    mouse.input.setAttribute('aria-label', 'Sensitivity multiplier');
    fps.input.setAttribute('aria-label', 'FPS limit');
    windowModeBox.select.setAttribute('aria-label', 'Window mode');
    resolutionBox.select.setAttribute('aria-label', 'Resolution');
    const steamDialog = outbreakDialog(choice => updateOutbreak(choice), () => outbreakCall?.cancel());
    const graphicsDialog = confirmDialog({
        eyebrow : 'GRAPHICS',
        glyph : '\uE7F4',
        title : 'Use Vulkan?',
        text : 'Normal is DirectX 11. You can change this later in the gear menu.',
        ok : 'Normal',
        cancel : 'Vulkan',
        dismiss : 'ok'
    });
    const voteDialog = confirmDialog(
        {eyebrow : 'SEASON VOTE', glyph : '\uE73E', title : '', text : '', ok : 'Open vote', cancel : 'Later'});
    const voteAsked = new Set<string>();
    const picker = uninstallPicker({
        busy : () => shell.busy,
        setBusy : v => { shell.busy = v; },
        toast : text => shell.showToast(text),
        done : () => {
            void (async () => {
                snapshot = await rpc<Snapshot>('session.snapshot');
                pbBytes = null;
                await loadSeasons();
            })();
        },
    });
    const el = h('div', {style : {position : 'absolute', inset : '0'}}, ambient.el, h('div.home', left, center, right),
                 menuCatcher, menu, gearMenu, steamDialog.el, voteDialog.el, uninstallGameDialog.el, graphicsDialog.el,
                 picker.el, messages.dialog);

    const state = (a: Account) => a.inGame ? 'In game' : a.canSignInSilently ? 'Ready' : 'Sign-in needed';

    function accountRow(entry: Account, compact: boolean) {
        const s = state(entry);
        const dot = s === 'In game' ? colors.good : s === 'Ready' ? colors.accent : colors.dim;
        const row =
            h('div.account-row', avatar(compact ? 34 : 36, entry.displayName, entry.avatarUrl, dot),
              h('div.who', h('div.strong.nowrap.name', entry.displayName),
                h('div.body.state',
                  {style : {color : s === 'In game' ? colors.good
                                    : s === 'Ready' ? colors.muted
                                                    : colors.accent}},
                  s)));
        if (!compact && entry.playerId === selected()) {
            const check = icon('', 'check-mark');
            row.append(check);
        }
        const button = h('button.row-button', {type : 'button', style : {padding : '7px 8px', marginBottom : '2px'}},
                         row) as HTMLButtonElement;
        if (compact && entry.playerId === selected()) button.classList.add('selected');
        button.onclick = async () => {
            closeMenu();
            if (shell.busy || entry.playerId === selected()) return;
            try {
                snapshot = await rpc<Snapshot>('accounts.select', {id : entry.playerId});
            } catch (e) {
                if (!isCanceled(e)) shell.showToast(messageOf(e));
                return;
            }
            openServers(false);
            serverChoice = {available : false};
            renderServers();
            seasons = offlineSeasons();
            seasonPick = autoSeason();
            autoPick = true;
            handPicked = false;
            renderSeasons();
            render();
            searchResults = null;
            searchedFor = '';
            queueSearch();
            await Promise.all([ loadProfile(), loadSocial(), loadSeasons() ]);
        };
        return button;
    }

    let previewPatch: ((s: Snapshot) => void)|null = null;
    async function refreshAccounts() {
        snapshot = await rpc<Snapshot>('session.snapshot');
        if (disposed) return;
        previewPatch?.(snapshot);
        if (snapshot.accounts.length === 0) {
            shell.showLogin(false);
            return;
        }
        render();
        const account = selectedAccount();
        if (!outbreakAutoTried && needsOutbreak() && snapshot.outbreak!.steam && !snapshot.outbreak!.installing &&
            !shell.busy && !outbreakCall && account?.canSignInSilently && !account.inGame &&
            shell.info.mode === 'launcher') {
            outbreakAutoTried = true;
            updateOutbreak();
        }
    }

    function render() {
        if (!snapshot) return;
        const account = selectedAccount();
        if (!account) return;
        messages.setAccount(account.canSignInSilently ? account.playerId : null);
        renderAccounts(account);
        renderHero();
        renderPlay(account);
    }

    let accountsKey = '';
    function renderAccounts(account: Account) {
        if (!snapshot) return;
        const key = JSON.stringify([
            snapshot.selected, snapshot.accountLimit, pickedSeason().name,
            snapshot.accounts.map(a => [a.playerId, a.displayName, a.avatarUrl, state(a)])
        ]);
        if (key === accountsKey) return;
        accountsKey = key;
        accountAvatarHost.replaceChildren(avatar(28, account.displayName, account.avatarUrl));
        const multiple = snapshot.accountLimit > 1, full = snapshot.accounts.length >= snapshot.accountLimit;
        menuHeader.textContent = tracked(multiple ? 'ACCOUNTS' : 'ACCOUNT');
        show(addAccountItem, multiple);
        brandSub.textContent = multiple ? 'Developer' : pickedSeason().name;
        show(devAccountsSection, multiple);
        if (multiple) devAccountList.replaceChildren(...snapshot.accounts.map(a => accountRow(a, true)));
        devAddAccount.disabled = full;
        menuAccounts.replaceChildren(...snapshot.accounts.map(a => accountRow(a, false)));
        addAccountItem.disabled = full;
        addAccountLabel.textContent = full ? 'Account limit reached' : 'Add another account';
        signOutLabel.textContent = 'Sign out of ' + account.displayName;
        signOutItem.disabled = account.inGame;
    }

    function renderPlay(account: Account) {
        if (!snapshot || shell.busy) return;
        if (!account.inGame && !isPb(pickedSeason())) {
            renderSeasonPlay(account);
            return;
        }
        if (!account.inGame) {
            renderEnded();
            return;
        }
        if (account.inGame)
            setPlay('', stopArmed ? 'CONFIRM' : 'STOP GAME', true, `${account.displayName} is playing`,
                    stopArmed
                        ? 'Click again to close the game.'
                        : 'In game for ' + elapsed(snapshot.nowTicks - (account.gameStartTicks ?? snapshot.nowTicks)));
        else if (!account.canSignInSilently)
            setPlay('', 'SIGN IN', true, 'Sign-in needed', `${account.displayName}'s login expired.`);
        else if (snapshot.needsGameSetup)
            setPlay(GLYPH_DOWNLOAD, 'INSTALL', true, 'Not installed', 'Downloads with your Steam account.');
        else
            setPlay('', 'PLAY', true, 'Ready',
                    `Launches as ${account.displayName}.` +
                        (snapshot.runningCount > 0 ? ` ${snapshot.runningCount} other game${
                                                         snapshot.runningCount === 1 ? ' is' : 's are'} running.`
                                                   : ''));
    }

    function renderOutbreakLine() {
        const pending = needsOutbreak() || outbreakCall !== null;
        show(outbreakLine, pending && !shell.busy && pickedSeason().current);
        if (!pending) return;
        outbreakText.textContent = outbreakCall
                                       ? 'Outbreak' + (outbreakPercent !== null ? ` · ${outbreakPercent}%` : '...')
                                       : 'Outbreak is here';
        show(outbreakGet, !outbreakCall);
    }

    function setPlay(glyph: string, label: string, enabled: boolean, title: string, detail: string) {
        playIcon.textContent = glyph;
        show(playIcon, glyph !== GLYPH_PLAY);
        playLabel.textContent = tracked(label);
        playButton.disabled = !enabled;
        launchTitle.textContent = title;
        launchDetail.textContent = detail;
        const inGame = label === 'STOP GAME' || label === 'CONFIRM' || label === 'STOPPING';
        launchTitle.style.color = inGame && label !== 'CONFIRM' ? colors.good : 'var(--text)';
        playButton.classList.toggle('confirm', label === 'CONFIRM');
        playButton.classList.toggle('stop', inGame && label !== 'CONFIRM');
        gearButton.disabled = !(label === 'PLAY' || label === 'SIGN IN') || shell.busy;
        renderOutbreakLine();
        const trayLabel = label === 'PLAY'      ? 'Play RWND'
                          : label === 'SIGN IN' ? 'Sign in to play RWND'
                          : label === 'UPDATE'  ? 'Update RWND'
                          : label === 'PAUSE'   ? 'Updating Outbreak...'
                          : label === 'INSTALL' ? 'Open RWND'
                          : inGame              ? 'RWND is running'
                                                : 'Launching RWND...';
        shell.updateTray(selectedAccount()?.displayName ?? null, trayLabel,
                         label === 'PLAY' || label === 'SIGN IN' || label === 'UPDATE');
    }

    const elapsed = (ticks: number) => {
        const minutes = ticks / 600_000_000;
        return minutes < 1    ? 'less than a minute'
               : minutes < 60 ? `${Math.floor(minutes)} min`
                              : `${Math.floor(minutes / 60)} h ${Math.floor(minutes % 60)} min`;
    };

    function openMenu() {
        const r = switcher.getBoundingClientRect(), root = el.getBoundingClientRect();
        menu.style.left = r.left - root.left + 'px';
        menu.style.top = r.bottom - root.top + 6 + 'px';
        show(menu, true);
        show(menuCatcher, true);
        openModal(menu, closeMenu);
        menu.animate([ {opacity : 0}, {opacity : 1} ], {duration : 150});
    }
    function closeMenu() {
        show(menu, false);
        show(menuCatcher, false);
        closeModal(menu);
    }
    switcher.onclick = async () => {
        await refreshAccounts();
        menu.classList.contains('hidden') ? openMenu() : closeMenu();
    };
    menuCatcher.onmousedown = () => closeMenu();
    const add = () => {
        closeMenu();
        if (!shell.busy && snapshot && snapshot.accounts.length < snapshot.accountLimit) shell.showLogin(true);
    };
    addAccountItem.onclick = add;
    devAddAccount.onclick = add;

    async function signOut() {
        closeMenu();
        const account = selectedAccount();
        if (shell.busy || !account) return;
        shell.busy = true;
        try {
            const result = await rpc<{revoked : boolean}>('accounts.signOut', {id : account.playerId});
            shell.showToast(
                result.revoked
                    ? `Signed out of ${account.displayName}. Game saves are kept.`
                    : `Signed out of ${
                          account
                              .displayName} on this PC. The server couldn't confirm; revoke it from account security on the website.`);
        } catch (e) {
            if (!isCanceled(e)) shell.showToast(messageOf(e));
        } finally {
            shell.busy = false;
        }
        profileShown = null;
        await refreshAccounts();
        if (snapshot && snapshot.accounts.length > 0) await Promise.all([ loadProfile(), loadSocial() ]);
    }
    signOutItem.onclick = signOut;

    const gb = (bytes: number) =>
        bytes >= 10 * 1024 ** 3 ? `${Math.round(bytes / 1024 ** 3)} GB` : `${(bytes / 1024 ** 3).toFixed(1)} GB`;
    async function uninstallGameFiles(which: GameTarget = PARA_BELLUM) {
        if (shell.busy) return;
        const P = seasonParam(which);
        try {
            const plan = await rpc<{bytes : number; gameFolder : boolean}>('gameFiles.uninstall', {...P});
            if (!plan.bytes) {
                shell.showToast('No game files to remove.');
                return;
            }
            if (!await uninstallGameDialog.ask(
                    {title : `Uninstall ${which.name}?`, text : `Frees ${gb(plan.bytes)}. Saves and logins stay.`}))
                return;
            shell.busy = true;
            const done = await rpc<{freed : number}>('gameFiles.uninstall', {confirm : true, ...P});
            shell.showToast(`Game files removed. ${gb(done.freed)} freed.`);
        } catch (e) {
            if (!isCanceled(e)) shell.showToast(messageOf(e));
            return;
        } finally {
            shell.busy = false;
        }
        snapshot = await rpc<Snapshot>('session.snapshot');
        pbBytes = null;
        await loadSeasons();
    }
    let seasons: SeasonEntry[] = [ WN_SEASON, SL_SEASON, CURRENT_SEASON ];
    let seasonPick = SL_ID, autoPick = true;
    let handPicked = false;
    const pickedSeason = () => seasons.find(s => s.id === seasonPick) ?? seasons.find(s => !isPb(s)) ?? CURRENT_SEASON;
    const pickedTarget = (): GameTarget => {
        const s = pickedSeason();
        return isPb(s) ? PARA_BELLUM : {season : s.id, name : s.name};
    };
    const initials = (name: string) =>
        name.split(/\s+/).filter(Boolean).slice(0, 2).map(w => w[0]).join('').toUpperCase();
    let pbBytes: number|null = null;
    let pbMeasuring = false;
    let previewPbFiles = false;

    function seasonRow(s: SeasonEntry) {
        const ended = isPb(s) || !!s.ended;
        const locked = !ended && !s.access && !s.canInstall && !s.installed;
        const row = h('div.season-row', h('div.season-mark', initials(s.name)),
                      h('div.who', h('div.strong.nowrap.name', s.name.toUpperCase()),
                        h('div.body.state', ended    ? ranOf(s) || 'Ended'
                                            : locked ? 'Soon'
                                                     : s.code)),
                      locked || ended ? icon(GLYPH_LOCK, 'season-lock') : null);
        const button = h('button.row-button.season-button', {type : 'button'}, row) as HTMLButtonElement;
        button.classList.toggle('selected', s.id === seasonPick);
        button.classList.toggle('locked', locked);
        button.classList.toggle('ended', ended);
        if (locked) {
            button.setAttribute('aria-disabled', 'true');
            tooltip(button, 'Coming soon');
        }
        if (ended) tooltip(button, 'Ended');
        button.onclick = () => {
            if (locked || shell.busy) return;
            if (!addonsPageEl.classList.contains('hidden')) selectTab(false);
            handPicked = true;
            autoPick = false;
            if (s.id === seasonPick) return;
            seasonPick = s.id;
            renderSeasons();
            render();
            renderServers();
            renderOutbreakLine();
            followSeason();
        };
        return button;
    }
    let seasonsKey = '';
    function renderSeasons() {
        const key = JSON.stringify([ seasons, seasonPick ]);
        if (key === seasonsKey) return;
        seasonsKey = key;
        const hadFocus = seasonList.contains(document.activeElement);
        seasonList.replaceChildren(...seasons.map(seasonRow));
        if (hadFocus) seasonList.querySelector<HTMLElement>('.selected')?.focus();
        showVerifyTarget();
    }
    const verifyTarget = (): GameTarget|null => {
        const picked = pickedSeason();
        const here = seasons.filter(x => !isPb(x) && x.installed);
        const s = here.includes(picked) ? picked : here.find(x => x.access) ?? here[0];
        return s ? {season : s.id, name : s.name} : null;
    };
    function showVerifyTarget() {
        const target = verifyTarget();
        verifyHint.textContent =
            target ? `Finds and repairs damaged or missing ${target.name} files.` : 'Install a game first.';
        verifyGame.disabled = !target;
    }

    const slFallback = (): SeasonEntry => ({...SL_SEASON, installed : !!snapshot?.seasonGames?.[SL_ID]?.gamePath});

    function withWhiteNoise(list: SeasonEntry[], wasOpen = false): SeasonEntry[] {
        const installed = !!snapshot?.seasonGames?.[WN_ID]?.gamePath;
        const fromServer = list.find(s => s.id === WN_ID);
        const wn: SeasonEntry = {
            ...(fromServer ?? {...WN_SEASON, access : wasOpen}),
            installed : (fromServer?.installed ?? false) || installed
        };
        wn.canInstall = true;
        return [ wn, ...list.filter(s => s.id !== WN_ID) ];
    }
    const offlineSeasons = () => withWhiteNoise([ slFallback(), CURRENT_SEASON ], wnWasOpen(selected()));

    function autoSeason(): string {
        const wnOpen = seasons.some(s => s.id === WN_ID && s.access), last = stored(LAST_PLAYED);
        if (wnOpen && stored(SEASON_SEEN) !== WN_ID) return WN_ID;
        if (last && seasons.some(s => s.id === last && !isPb(s) && s.access && s.installed)) return last;
        return wnOpen ? WN_ID : SL_ID;
    }

    async function loadSeasons() {
        const id = selected(), account = selectedAccount();
        let list: SeasonEntry[]|null = null;
        if (id && account?.canSignInSilently) {
            const answer =
                await rpc<{available : boolean; seasons?: SeasonEntry[]}>('seasons.list', {id}).catch(() => null);
            if (disposed || id !== selected()) return;
            if (answer?.available && answer.seasons?.some(s => s.id === SL_ID)) list = answer.seasons;
        }
        if (list) {
            const wnForAll = !!list.find(s => s.id === WN_ID)?.open;
            seasons = withWhiteNoise([
                ...list.filter(s => !isPb(s))
                    .map(s => s.id === SL_ID && wnForAll && !s.access ? {...s, ended : true, canInstall : false} : s),
                ...list.filter(isPb).map(s => ({...s, ended : true}))
            ]);
            if (wnForAll !== onlineOfWn) {
                onlineOfWn = wnForAll;
                presence = null;
                void loadSocial();
            }
            if (!seasons.some(isPb)) seasons.push(CURRENT_SEASON);
            rememberWnOpen(id!, seasons[0].access);
        } else
            seasons = offlineSeasons();
        if (shell.homeSeason) {
            if (seasons.some(s => s.id === shell.homeSeason)) {
                seasonPick = shell.homeSeason;
                autoPick = false;
                handPicked = true;
            }
            shell.homeSeason = null;
        }
        const opened = !handPicked && !shell.busy && !modalOpen() && seasons[0].access && stored(SEASON_SEEN) !== WN_ID;
        const free = !shell.busy && !modalOpen();
        if (autoPick && free || opened) seasonPick = autoSeason();
        if (free) autoPick = false;
        if (seasonPick === WN_ID && seasons[0].access) store(SEASON_SEEN, WN_ID);
        if (!seasons.some(s => s.id === seasonPick && (isPb(s) || s.ended || s.access || s.canInstall || s.installed)))
            seasonPick = SL_ID;
        renderSeasons();
        if (!shell.busy) {
            render();
            renderServers();
            renderOutbreakLine();
        }
        followSeason();
    }

    function renderHero() {
        const s = pickedSeason();
        const ended = isPb(s);
        heroTitle.textContent = s.name.toUpperCase();
        showSeasonTitle();
        heroTagline.textContent = ended || s.ended ? ('Ended. ' + (ranOf(s) ? ranOf(s) + '.' : '')).trim()
                                  : s.access       ? 'Queue Quick Play and Ranked on RWND.'
                                                   : 'Coming soon.';
        show(gearButton, !ended && s.installed);
        show(pbUninstall, ended && pbBytes !== 0 && !snapshot?.needsGameSetup);
        featured.classList.toggle('other-season', !ended);
        featured.classList.toggle('ended-season', ended);
        if (ended)
            media.useNone();
        else
            media.useSeason(s.access ? s.id : null);
    }

    function ladderSeason(): LadderSeason {
        const s = pickedSeason();
        return s.id === WN_ID && s.access ? 'whitenoise' : 'shadowlegacy';
    }
    let ladderShown: LadderSeason|null = null;
    function followSeason() {
        const id = profileShown, name = seasonOwner;
        if (!id || !name || ladderShown === null || ladderShown === ladderSeason() || shell.info.mode === 'preview')
            return;
        statSkeleton(true, [ rank, rating, record, kd ]);
        void loadLadderRow(id, name);
        void loadExtras(id);
    }
    let seasonOwner = '';
    function showSeasonTitle(name?: string) {
        if (name) seasonOwner = name;
        seasonChip.classList.toggle('named', !!seasonOwner && pickedSeason().id !== ladderSeason());
        seasonTitle.textContent =
            !seasonOwner ? 'Your season'
                         : `${seasonOwner}'s ${pickedSeason().id === ladderSeason() ? '' : 'Shadow Legacy '}season`;
    }

    function renderSeasonPlay(account: Account) {
        const s = pickedSeason();
        if (!account.canSignInSilently)
            setPlay(GLYPH_SIGN_IN, 'SIGN IN', true, 'Sign-in needed', `${account.displayName}'s login expired.`);
        else if (s.ended)
            setPlay(GLYPH_LOCK, 'PLAY', false, 'Ended',
                    s.installed ? `${ranOf(s)} · On this PC` : ranOf(s) || 'Play White Noise.');
        else if (s.installed && s.access)
            setPlay(GLYPH_PLAY, 'PLAY', true, 'Ready', `Launches as ${account.displayName}.`);
        else if (s.installed)
            setPlay(GLYPH_LOCK, 'PLAY', false, 'Installed', 'Opens soon.');
        else if (s.canInstall)
            setPlay(GLYPH_DOWNLOAD, 'INSTALL', true, 'Not installed', 'Downloads with your Steam account.');
        else
            setPlay(GLYPH_DOWNLOAD, 'INSTALL', false, 'Not installed', 'Opens soon.');
    }

    function renderEnded() {
        const installed = previewPbFiles || !snapshot?.needsGameSetup;
        setPlay(GLYPH_LOCK, 'PLAY', false, 'Ended',
                !installed || pbBytes === 0 ? 'No files on this PC.'
                : pbBytes === null          ? PB_RAN
                                            : `${PB_RAN} · ${gb(pbBytes)} on this PC`);
        show(pbUninstall, installed && pbBytes !== 0);
        if (installed && pbBytes === null && !pbMeasuring) {
            pbMeasuring = true;
            rpc<{bytes : number}>('gameFiles.uninstall', {})
                .then(plan => { pbBytes = plan.bytes; }, () => {})
                .finally(() => {
                    pbMeasuring = false;
                    if (!disposed && !shell.busy && isPb(pickedSeason())) render();
                });
        }
    }

    async function seasonAction(account: Account) {
        const s = pickedSeason();
        if (isPb(s) || s.ended) return;
        if (!account.canSignInSilently) {
            shell.showLogin(false, account.playerId);
            return;
        }
        if (s.installed) {
            try {
                await rpc('seasons.play', {id : account.playerId, season : s.id});
            } catch (e) {
                if (!isCanceled(e)) shell.showToast(messageOf(e));
                await loadSeasons();
            }
            return;
        }
        if (s.canInstall && !shell.busy) shell.showGameSetup(false, false, pickedTarget());
    }

    function checkNav(which: 'home'|'news'|'settings'|'messages'|'leaderboard'|'addons') {
        navLeaderboard.classList.toggle('checked', which === 'leaderboard');
        navMessages.classList.toggle('checked', which === 'messages');
        navHome.classList.toggle('checked', which === 'home');
        navNews.classList.toggle('checked', which === 'news');
        navAddons.classList.toggle('checked', which === 'addons');
        navSettings.classList.toggle('checked', which === 'settings');
        for (const n of [navHome, navNews, navMessages, navLeaderboard, navAddons, navSettings])
            n.classList.contains('checked') ? n.setAttribute('aria-current', 'page')
                                            : n.removeAttribute('aria-current');
    }
    function showPage(page: HTMLElement) {
        for (const p of [generalPage, newsPage, settingsPage, messagesPage, leaderboardPageEl, addonsPageEl])
            show(p, p === page);
        const settings =
            page === settingsPage || page === messagesPage || page === leaderboardPageEl || page === addonsPageEl;
        show(tabBar, !settings);
        show(settingsHeading, settings);
        settingsHeading.textContent = page === messagesPage        ? 'Messages'
                                      : page === leaderboardPageEl ? 'Leaderboard'
                                      : page === addonsPageEl      ? 'Addons'
                                                                   : 'Settings';
        messages.shown(page === messagesPage);
        board.shown(page === leaderboardPageEl);
        if (page === settingsPage || page === messagesPage) loadSettings();
        if (page === addonsPageEl) addons.render();
    }
    function selectTab(news: boolean) {
        tabGeneral.classList.toggle('checked', !news);
        tabNews.classList.toggle('checked', news);
        checkNav(news ? 'news' : 'home');
        showPage(news ? newsPage : generalPage);
        if (news && newsAt && Date.now() - newsAt > 10 * 60_000) void loadNews();
    }
    navHome.onclick = () => selectTab(false);
    navNews.onclick = () => selectTab(true);
    tabGeneral.onclick = () => selectTab(false);
    tabNews.onclick = () => selectTab(true);
    navSettings.onclick = () => {
        checkNav('settings');
        showPage(settingsPage);
    };
    const openAddons = () => {
        checkNav('addons');
        showPage(addonsPageEl);
    };
    navAddons.onclick = openAddons;
    const openMessages = (name?: string) => {
        checkNav('messages');
        showPage(messagesPage);
        if (name) messages.open(name);
    };
    navMessages.onclick = () => openMessages();
    const openWebsite = (path: string) => rpc('shell.openWebsite', {path});
    const openLeaderboard = () => {
        checkNav('leaderboard');
        showPage(leaderboardPageEl);
    };
    navLeaderboard.onclick = openLeaderboard;
    leaderboardLink.onclick = openLeaderboard;
    pbUninstall.onclick = () => {
        if (!shell.busy && !selectedAccount()?.inGame) void uninstallGameFiles(PARA_BELLUM);
    };
    motdClose.onclick = () => {
        if (motd) {
            motdHidden = motd.id + motd.text;
            try {
                localStorage.setItem('rwnd.motd.hidden', motdHidden);
            } catch {
            }
        }
        renderMotd();
    };
    motdLink.onclick = () => {
        if (motd?.link) void openWebsite(motd.link);
        motdClose.click();
    };

    async function loadProfile() {
        const account = selectedAccount();
        if (!account) return;
        const id = account.playerId;
        profileShown = id;
        showSeasonTitle(account.displayName);
        seasonFace.replaceChildren(avatar(30, account.displayName, account.avatarUrl));
        show(seasonChip, false);
        statSkeleton(true);
        if (!account.canSignInSilently) {
            statSkeleton(false);
            rank.sub.textContent = 'Sign in to load stats';
            return;
        }
        try {
            const profile = await rpc<Profile>('accounts.profile', {id});
            if (profile.id === id && !shell.busy) await refreshAccounts();
            if (profileShown === id) showProfile(profile);
            if (profileShown === id) loadServers();
            if (profileShown === id) void askVote(id);
            if (profileShown === id) void loadLadderRow(id, profile.displayName);
            if (profileShown === id) void loadExtras(id);
        } catch (e) {
            if (profileShown === id) statSkeleton(false);
            if (kindOf(e) === 'loginRequired') {
                if (profileShown === id) {
                    rank.sub.textContent = 'Sign in to load stats';
                    await refreshAccounts();
                }
            } else if (kindOf(e) === 'canceled') {
            } else if (profileShown === id)
                rank.sub.textContent = 'Stats unavailable';
        }
    }

    function statSkeleton(on: boolean, cards = [ rank, rating, record, kd, level ]) {
        for (const s of cards) {
            s.card.querySelectorAll(':scope > .skel-stack').forEach(x => x.remove());
            show(s.value, !on);
            show(s.sub, !on);
            if (on) {
                s.value.textContent = '-';
                s.sub.textContent = '';
                s.card.append(h('div.skel-stack', {style : {marginTop : '10px'}}, skel('62%', 22), skel('42%', 12)));
            }
        }
        if (on) rankIconHost.replaceChildren();
    }

    async function loadLadderRow(id: string, name: string) {
        const season = ladderShown = ladderSeason();
        try {
            const {row, ladder, place} = await findRow(season, id, name);
            if (profileShown !== id || ladder.loading || season !== ladderSeason()) return;
            showLadderRow(row, ladder, place);
        } catch (e) {
            if (kindOf(e) !== 'canceled' && profileShown === id && season === ladderSeason()) showLadderRow(null, null);
        }
    }

    function showLadderRow(row: LadderRow|null, ladder: Ladder|null, place = 0) {
        statSkeleton(false);
        const wn = ladderSeason() === 'whitenoise';
        seasonChipText.textContent = (wn ? 'WN · ' : 'SL · ') + (ladder?.season ? seasonLabel(ladder.season)
                                                                 : wn           ? 'S3'
                                                                                : 'S2');
        show(seasonChip, true);
        if (!row) {
            rankIconHost.replaceChildren(rankBadge('Unranked', 56, 0, isClassic(ladder?.ladder)));
            rank.value.textContent = 'Unranked';
            rank.sub.textContent = ladder ? 'Play Ranked to place' : 'Stats unavailable';
            fitRank();
            rating.value.textContent = '-';
            rating.sub.textContent = '';
            record.value.textContent = '0-0';
            record.sub.textContent = 'No matches yet';
            kd.value.textContent = '-';
            kd.sub.textContent = '';
            return;
        }
        const name = rankOf(row, ladder!.ladder, ladder!.season);
        rankIconHost.replaceChildren(rankBadge(name, 56, place, isClassic(ladder!.ladder)));
        rank.value.textContent = name;
        rank.sub.textContent = place > 0 ? 'Champion #' + place : '#' + row.position + ' on the ladder';
        rating.value.textContent = ratingText(row.rating);
        rating.sub.textContent = 'Ranked';
        record.value.textContent = `${row.wins}-${row.losses}`;
        record.sub.textContent = row.wins + row.losses === 0
                                     ? 'No matches yet'
                                     : `${Math.round(100 * row.wins / (row.wins + row.losses))}% win rate`;
        const kills = row.kills ?? null, deaths = row.deaths ?? null;
        const known = kills != null && deaths != null && kills + deaths > 0;
        kd.value.textContent = known ? (kills! / Math.max(1, deaths!)).toFixed(2) : '-';
        kd.sub.textContent = known ? `${Math.round(kills!).toLocaleString('en-US')} kills` : '';
        fitRank();
    }

    async function loadExtras(id: string) {
        try {
            const season = ladderSeason();
            const extras = await rpc<HomeExtras>('home.extras', {id, season});
            if (profileShown === id && season === ladderSeason()) showExtras(extras);
        } catch {
        }
    }

    const MAP_NAMES: Record<string, string> = {
        themepark : 'Theme Park',
        kafe : 'Kafe',
        hereford : 'Hereford Base',
        plane : 'Presidential Plane',
        university : 'Bartlett University'
    };
    const mapName = (stored: string) => {
        const night = /-night(-|$)/i.test(stored),
              map = stored.replace(/(-(night|day|ranked|bomb|hostage|secure))+$/i, '');
        return plainMap(map) + (night ? ' Night' : '');
    };
    const plainMap = (map: string) =>
        MAP_NAMES[map.toLowerCase()] ??
        (map.replace(/[_-]+/g, ' ').trim().replace(/\b\w/g, c => c.toUpperCase()) || 'Match');
    const modeName = (playlist: string) => playlist === 'Ranked'     ? 'Ranked'
                                           : playlist === 'Unranked' ? 'Unranked'
                                                                     : 'Quick Play';

    function recentRow(m: RecentMatch) {
        const win = m.outcome === 'Win', loss = m.outcome === 'Loss';
        const mark = h('div.result' + (win    ? '.win'
                                       : loss ? '.loss'
                                              : ''),
                       win                    ? 'W'
                       : loss                 ? 'L'
                       : m.outcome === 'Draw' ? 'D'
                                              : '-');
        const delta = m.ratingBefore != null && m.ratingAfter != null && !m.rolledBack
                          ? Math.round(m.ratingAfter - m.ratingBefore)
                          : null;
        const change = h('div.delta' + (delta == null ? ''
                                        : delta >= 0  ? '.up'
                                                      : '.down'),
                         m.rolledBack    ? 'Rolled back'
                         : delta == null ? ''
                                         : (delta >= 0 ? '+' : '−') + Math.abs(delta));
        return h('div.recent-row', mark, h('div.recent-map.nowrap', mapName(m.map)),
                 h('div.recent-mode', modeName(m.playlist)), h('div.recent-kd', `${m.kills}-${m.deaths}`), change);
    }

    function showExtras(x: HomeExtras) {
        const matches = (x.matches ?? []).slice(0, 3);
        show(recentButton, matches.length > 0);
        recentList.replaceChildren(...matches.map(recentRow));
        show(recentList, recentOpen && matches.length > 0);
        fitRecent();
    }

    async function askVote(id: string) {
        try {
            const poll = await rpc<{id : string; title : string; question : string | null}|null>('polls.pending', {id});
            if (!poll || voteAsked.has(poll.id) || profileShown !== id) return;
            voteAsked.add(poll.id);
            if (await voteDialog.ask({title : poll.title, text : poll.question || 'Pick the next season.'}))
                await openWebsite('vote');
        } catch {
        }
    }

    function showProfile(profile: Profile) {
        showSeasonTitle(profile.displayName);
        seasonFace.replaceChildren(avatar(30, profile.displayName, profile.avatarUrl));
        level.card.querySelectorAll(':scope > .skel-stack').forEach(x => x.remove());
        show(level.value, true);
        show(level.sub, true);
        level.value.textContent = profile.progression ? String(profile.progression.level) : '-';
        level.sub.textContent = profile.wallet ? `${profile.wallet.renown.toLocaleString('en-US')} Renown` : '';
        fitRank();
    }

    let motd: Motd|null = null;
    let motdHidden = (() => {
        try {
            return localStorage.getItem('rwnd.motd.hidden') ?? '';
        } catch {
            return '';
        }
    })();
    let motdPreview = false;
    function renderMotd() {
        const key = motd ? motd.id + motd.text : '';
        const on = !!motd && motdHidden !== key && (motdPreview || motdSeenBefore !== key);
        show(motdBar, on);
        if (!motd || !on) return;
        if (!motdPreview) try {
                localStorage.setItem(MOTD_SEEN, key);
            } catch {
            }
        motdText.textContent = motd.text;
        motdBar.classList.toggle('warning', motd.tone === 'warning');
        motdIcon.textContent = motd.tone === 'warning' ? GLYPH_WARNING : GLYPH_INFO;
        show(motdLink, !!motd.link);
        fitRecent();
    }
    async function loadMotd() {
        const next = await rpc<Motd|null>('motd.get').catch(() => undefined);
        if (next === undefined || disposed) return;
        motd = next && next.text ? next : null;
        renderMotd();
    }

    let newsAt = 0;
    const newsError = () =>
        stateCard('\uE783', 'News is unavailable right now', 'Check your connection, or try again in a moment.', {
            label : 'Retry',
            run : () => {
                newsList.replaceChildren();
                void loadNews();
            }
        });
    async function loadNews() {
        if (newsList.childElementCount === 0)
            newsList.replaceChildren(...[0, 1].map(() => h('div.glass.news-card.skel-stack', skel('30%', 12),
                                                           skel('60%', 24), skel('92%', 14), skel('78%', 14))));
        try {
            const items = await rpc<Announcement[]>('news.announcements');
            const sorted =
                [...items ]
                    .sort((a, b) => (Number(b.banner) - Number(a.banner)) || (b.publishTicks - a.publishTicks))
                    .slice(0, 30);
            newsList.replaceChildren(...sorted.map(newsCard));
            newsAt = Date.now();
            if (items.length === 0) newsList.append(emptyNews());
        } catch (e) {
            if (kindOf(e) !== 'canceled' && !newsList.querySelector('.news-card:not(.skel-stack)'))
                newsList.replaceChildren(newsError());
        }
    }

    function newsCard(item: Announcement) {
        const meta = h(
            'div.meta', h('span.eyebrow', {
                style : {
                    color : item.severity === 'Critical' || item.severity === 'Warning' ? 'var(--bad)' : 'var(--accent)'
                }
            },
                          tracked(item.category.toUpperCase()) + '   ·   ' + item.publishDate));
        if (item.banner) meta.append(h('div.chip.pinned', h('span.eyebrow', 'PINNED')));
        const more = h('button.link', {type : 'button'}, h('span', 'Read on the website'), icon('', 'chev')) as
                     HTMLButtonElement;
        more.onclick = () => openWebsite('Update/' + item.id);
        return h('div.glass.news-card', meta, h('div.title', item.title), h('div.body', item.body), more);
    }

    function emptyNews() {
        const roadmap = h('button.link', {type : 'button'}, 'Explore the roadmap') as HTMLButtonElement;
        roadmap.style.marginTop = '14px';
        roadmap.onclick = () => openWebsite('Roadmap');
        return h('div.glass.news-card', {style : {padding : '22px 24px'}},
                 h('div.eyebrow.accent', {style : {fontSize : '12px'}}, tracked('NEWSROOM · STANDING BY')),
                 h('div.title', {style : {fontSize : '22px', marginTop : '8px'}}, 'The next transmission is ahead.'),
                 h('div.body', {style : {marginTop : '8px'}},
                   'No announcements are published yet. Updates from the team will appear here and on the website.'),
                 roadmap);
    }

    const note = (text: string) => h('div.body.note', text);

    let serverChoice: ServerChoice = {available : false};
    let serversFor: string|null = null;
    let serversSaving = false;
    const serversOpen = () => !serversList.classList.contains('hidden');
    const regionName = (r: {id: string; name : string}) => REGION_NAMES[r.id] ?? r.name;

    async function loadServers() {
        const id = selected();
        const account = selectedAccount();
        if (!id || !account?.canSignInSilently) {
            serverChoice = {available : false};
            serversFor = id;
            renderServers();
            return;
        }
        if (serversSaving || serversOpen()) return;
        const choice = await rpc<ServerChoice>('servers.get', {id}).catch(() => null);
        if (!choice || disposed || id !== selected() || serversSaving || serversOpen()) return;
        serverChoice = choice;
        serversFor = id;
        renderServers();
    }

    function renderServers() {
        const regions = serverChoice.regions ?? [];
        const allowed = serverChoice.allowed ?? [];
        const serversShown = serverChoice.available && regions.length > 1 && serversFor === selected() &&
                             !pickedSeason().ended && pickedSeason().access;
        show(servers, serversShown);
        featured.classList.toggle('with-servers', serversShown);
        const on = regions.filter(r => allowed.includes(r.id));
        serversValue.textContent = on.length === regions.length ? 'Global'
                                   : on.length === 1            ? on[0].name + ' only'
                                                                : on.map(r => r.name).join(' + ');
        serversList.replaceChildren(...regions.map(r => {
            const check = new CheckBox(regionName(r), allowed.includes(r.id), v => saveServers(r.id, v));
            check.disabled = serversSaving || allowed.includes(r.id) && on.length === 1;
            return h('div.servers-row', check.el);
        }));
    }

    async function saveServers(region: string, value: boolean) {
        const id = selected();
        if (!id || !serverChoice.available) return;
        const before = serverChoice;
        const allowed = (serverChoice.regions ?? [])
                            .map(r => r.id)
                            .filter(r => r === region ? value : (before.allowed ?? []).includes(r));
        if (allowed.length === 0) {
            renderServers();
            return;
        }
        serverChoice = {...before, allowed};
        serversSaving = true;
        renderServers();
        try {
            const saved = await rpc<ServerChoice>('servers.set', {id, allowed});
            if (id === selected()) serverChoice = saved;
        } catch (e) {
            if (id === selected()) serverChoice = before;
            if (kindOf(e) !== 'canceled') shell.showToast(messageOf(e));
        } finally {
            serversSaving = false;
            renderServers();
        }
    }

    function openServers(open: boolean) {
        show(serversList, open);
        serversButton.classList.toggle('open', open);
        if (open) renderServers();
    }
    serversButton.onclick = () => openServers(!serversOpen());
    const onServersOutside = (e: MouseEvent) => {
        if (serversOpen() && !servers.contains(e.target as Node)) openServers(false);
    };
    document.addEventListener('mousedown', onServersOutside);

    let onlineOfWn = false;
    async function loadSocial() {
        const id = selected(), ofWn = onlineOfWn;
        const result =
            await rpc<{
                friends : FriendList | null; note : string | null; presence : PresenceFeed | null; canceled : boolean
            }>('social.load', ofWn ? {id, season : WN_ID} : {id})
                .catch(() => null);
        if (!result || result.canceled || disposed) return;
        if (id !== selected() || ofWn !== onlineOfWn) return;
        if (result.friends && id) notifyNewRequests(id, result.friends);
        friends = result.friends;
        friendsNote = result.note;
        presence = result.presence ?? presence;
        renderSocial();
    }

    function notifyNewRequests(id: string, list: FriendList) {
        const incoming = list.requests.filter(r => r.direction === 'Incoming' && r.person).map(r => r.person!.username);
        const seen = shell.seenRequests.get(id);
        if (seen && snapshot?.prefs.friendNotifications) {
            const fresh = incoming.filter(n => ![...seen].some(s => s.toLowerCase() === n.toLowerCase()));
            if (fresh.length === 1)
                shell.notify('New friend request', `${fresh[0]} wants to be friends on RWND.`);
            else if (fresh.length > 1)
                shell.notify('New friend requests',
                             `${fresh.slice(0, 3).join(', ')}${
                                 fresh.length > 3 ? ` and ${fresh.length - 3} more` : ''} want to be friends on RWND.`);
        }
        shell.seenRequests.set(id, new Set(incoming));
    }

    friendsTab.onclick = () => {
        setSocialTab(false);
        renderSocial();
        queueSearch();
    };
    onlineTab.onclick = () => {
        setSocialTab(true);
        renderSocial();
        queueSearch();
    };
    const setSocialTab = (online: boolean) => {
        friendsTab.classList.toggle('checked', !online);
        onlineTab.classList.toggle('checked', online);
    };
    searchInput.addEventListener('input', () => {
        renderSocial();
        queueSearch();
    });

    function queueSearch() {
        clearTimeout(searchTimer);
        if (friendsTab.classList.contains('checked') && searchInput.value.trim().length >= 2)
            searchTimer = window.setTimeout(search, 350);
        else {
            searchResults = null;
            searchedFor = '';
            searchNote = null;
        }
    }

    async function search() {
        const query = searchInput.value.trim();
        const id = selected();
        if (query.length < 2 || !id) return;
        if (!selectedAccount()?.canSignInSilently) {
            searchNote = 'Sign in to search for players.';
            renderSocial();
            return;
        }
        try {
            const people = await rpc<Person[]>('social.search', {id, query});
            if (searchInput.value.trim() !== query || id !== selected()) return;
            searchResults = people;
            searchedFor = query;
            searchNote = null;
        } catch (e) {
            if (kindOf(e) === 'canceled') return;
            searchNote = kindOf(e) === 'loginRequired' ? 'Sign in to search for players.' : messageOf(e);
        }
        renderSocial();
    }

    async function friendAction(button: HTMLButtonElement, action: string, username: string, done: string) {
        const id = selected();
        if (!id) return;
        button.disabled = true;
        try {
            await rpc('social.action', {id, action, username});
            shell.showToast(done);
            socialKey = '';
            await loadSocial();
        } catch (e) {
            if (kindOf(e) === 'canceled') return;
            button.disabled = false;
            shell.showToast(messageOf(e));
        }
    }

    const activity = (p: PresencePlayer) =>
        p.activity === 'InMatch' && p.match
            ? `In match · ${p.match.map}` + (p.match.round !== null && p.match.totalRounds !== null
                                                 ? ` · R${p.match.round}/${p.match.totalRounds}`
                                                 : '')
        : p.activity === 'InMatch'     ? 'In match'
        : p.activity === 'Matchmaking' ? 'Finding a match'
        : p.activity === 'MainMenu'    ? 'In menus'
                                       : 'Online';

    function section(title: string, count: number) {
        socialList.append(h('div.section-head' + (socialList.children.length === 0 ? '.first' : ''),
                            h('div.body', title), h('div.badge', h('span.eyebrow', String(count)))));
    }

    function personRow(name: string, avatarUrl: string|null, detail: string, dot: string, dim = false) {
        const face = avatar(36, name, avatarUrl, dot);
        if (dim) face.style.opacity = '0.55';
        return h('div.person', face,
                 h('div.who', h('div.strong.nowrap', {style : {opacity : dim ? '0.6' : '1'}}, name),
                   h('div.body.nowrap', detail)));
    }

    function actionRow(
        person: Person, detail: string, dot: string,
        actions: {label: string; style : 'primary' | 'chrome' | 'glass'; action : string; done : string;
                  tip?: string}[],
        below = false) {
        const row = personRow(person.username, person.avatarUrl, detail, dot);
        const buttons = h('div.actions' + (below ? '.below' : ''));
        for (const a of actions) {
            const b = (a.style === 'chrome' ? h('button.chrome-button', {type : 'button'}, a.label)
                                            : h(a.style === 'glass' ? 'button.btn.glass' : 'button.btn.primary',
                                                {type : 'button'}, a.label)) as HTMLButtonElement;
            if (a.tip) tooltip(b, a.tip);
            b.onclick = () => friendAction(b, a.action, person.username, a.done);
            buttons.append(b);
        }
        if (below)
            row.querySelector('.who')!.lastElementChild!.replaceWith(buttons);
        else
            row.append(buttons);
        return row;
    }

    let socialKey = '';
    function renderSocial() {
        const filter = searchInput.value.trim();
        const key = JSON.stringify([
            onlineTab.classList.contains('checked'), filter, friends, friendsNote, presence, searchResults, searchedFor,
            searchNote, requestsOpen, blockedOpen,
            (friends?.friends ?? []).map(f => f.person ? messages.unread(f.person.username) : 0)
        ]);
        if (key === socialKey) return;
        socialKey = key;
        const match = (name: string) => filter.length === 0 || name.toLowerCase().includes(filter.toLowerCase());
        const byName = new Map<string, PresencePlayer>();
        for (const p of presence?.players ?? [])
            if (!byName.has(p.displayName.toLowerCase())) byName.set(p.displayName.toLowerCase(), p);
        socialList.replaceChildren();

        const accepted = (friends?.friends ?? []).map(f => f.person).filter((p): p is Person => !!p);
        const online = accepted.filter(p => p.online);
        featureOnline.textContent = online.length > 0
                                        ? `${online.length} friend${online.length === 1 ? '' : 's'} online`
                                    : presence ? `${presence.onlinePlayers} online`
                                               : '';
        show(featureFriends, featureOnline.textContent !== '');
        featureFaces.replaceChildren(...online.slice(0, 3).map((p, i) => {
            const f = avatar(28, p.username, p.avatarUrl);
            if (i > 0) f.style.marginLeft = '-8px';
            return f;
        }));

        if (onlineTab.classList.contains('checked')) {
            const players = (presence?.players ?? []).filter(p => match(p.displayName));
            section('Online now', presence?.onlinePlayers ?? players.length);
            for (const p of players) socialList.append(personRow(p.displayName, p.avatarUrl, activity(p), colors.good));
            if (!presence)
                socialList.append(note('Presence is unavailable right now.'));
            else if (players.length === 0)
                socialList.append(
                    note(filter.length > 0 ? 'No one matches that name.' : 'No one is online right now.'));
            return;
        }

        if (!friends) {
            if (friendsNote)
                socialList.append(note(friendsNote));
            else
                for (let i = 0; i < 5; i++)
                    socialList.append(h('div.person.skeleton', skel('36px', 36, 18),
                                        h('div.who', skel(60 + (i * 13) % 30 + '%', 14), skel('40%', 11))));
            return;
        }
        const incoming =
            friends.requests.filter(r => r.direction === 'Incoming' && r.person && match(r.person.username));
        const outgoing =
            friends.requests.filter(r => r.direction === 'Outgoing' && r.person && match(r.person.username));
        if (incoming.length) {
            const foldable = incoming.length > 3 && filter.length === 0;
            if (foldable) {
                const head = h('div.section-head.blocked-head' + (requestsOpen ? '.open' : '') +
                                   (socialList.children.length === 0 ? '.first' : ''),
                               h('div.body', 'Requests'), h('div.badge', h('span.eyebrow', String(incoming.length))),
                               icon(GLYPH_CHEVRON, 'chev'));
                head.onclick = () => {
                    requestsOpen = !requestsOpen;
                    renderSocial();
                };
                socialList.append(head);
            } else
                section('Requests', incoming.length);
            if (foldable && !requestsOpen)
                socialList.append(requestStack(incoming.map(r => r.person!)));
            else
                for (const r of incoming)
                    socialList.append(actionRow(r.person!, 'Wants to be friends', colors.accent,
                                                [
                                                    {
                                                        label : 'Accept',
                                                        style : 'primary',
                                                        action : 'accept',
                                                        done : `You and ${r.person!.username} are now friends.`
                                                    },
                                                    {
                                                        label : 'Decline',
                                                        style : 'glass',
                                                        action : 'remove',
                                                        done : `Declined ${r.person!.username}'s request.`
                                                    }
                                                ],
                                                true));
        }
        if (outgoing.length) {
            section('Sent', outgoing.length);
            for (const r of outgoing)
                socialList.append(actionRow(r.person!, 'Request sent', colors.dim, [ {
                                                label : '',
                                                style : 'chrome',
                                                action : 'remove',
                                                done : `Cancelled your request to ${r.person!.username}.`,
                                                tip : 'Cancel request'
                                            } ]));
        }
        const byUser = (a: Person, b: Person) => a.username < b.username ? -1 : a.username > b.username ? 1 : 0;
        const shownOnline = online.filter(p => match(p.username)).sort(byUser);
        const shownOffline = accepted.filter(p => !p.online && match(p.username)).sort(byUser);
        if (shownOnline.length) {
            section('Online', shownOnline.length);
            for (const p of shownOnline) {
                const a = byName.get(p.username.toLowerCase());
                const row = personRow(p.username, p.avatarUrl, a ? activity(a) : 'Online', colors.good);
                messages.decorate(row, p.username);
                socialList.append(row);
            }
        }
        if (shownOffline.length) {
            section('Offline', shownOffline.length);
            for (const p of shownOffline) {
                const row = personRow(p.username, p.avatarUrl, 'Offline', colors.dim, true);
                messages.decorate(row, p.username);
                socialList.append(row);
            }
        }
        renderBlocked(match);
        if (filter.length >= 2) {
            renderSearch(filter, accepted);
            return;
        }
        if (accepted.length === 0 && incoming.length === 0 && outgoing.length === 0)
            socialList.append(note('No friends yet. Search for a player above to send a request.'));
        else if (shownOnline.length + shownOffline.length + incoming.length + outgoing.length === 0)
            socialList.append(note('No one matches that name.'));
    }

    let requestsOpen = false;
    function requestStack(people: Person[]) {
        const faces = h('div.stack', ...people.slice(0, 5).map(p => avatar(24, p.username, p.avatarUrl)));
        const view = h('button.btn.glass', {type : 'button'}, 'View all') as HTMLButtonElement;
        const row = h('div.person.request-stack', faces,
                      h('div.who', h('div.strong.nowrap', `${people.length} requests`)), h('div.actions', view));
        row.onclick = () => {
            requestsOpen = true;
            renderSocial();
        };
        return row;
    }

    let blockedOpen = false;
    function renderBlocked(match: (name: string) => boolean) {
        const blocked = (friends?.blocked ?? []).filter(b => match(b.username));
        if (blocked.length === 0) return;
        const head = h('div.section-head.blocked-head' + (blockedOpen ? '.open' : ''), h('div.body', 'Blocked'),
                       h('div.badge', h('span.eyebrow', String(blocked.length))), icon(GLYPH_CHEVRON, 'chev'));
        head.onclick = () => {
            blockedOpen = !blockedOpen;
            renderSocial();
        };
        socialList.append(head);
        if (!blockedOpen) return;
        for (const b of blocked)
            socialList.append(actionRow(
                {username : b.username, avatarUrl : b.avatarUrl, online : false}, 'Blocked', colors.dim,
                [ {label : 'Unblock', style : 'glass', action : 'unblock', done : `Unblocked ${b.username}.`} ]));
    }

    function renderSearch(filter: string, accepted: Person[]) {
        const friendNames = new Set(accepted.map(p => p.username.toLowerCase()));
        const pending =
            new Set((friends?.requests ?? []).filter(r => r.person).map(r => r.person!.username.toLowerCase()));
        const others =
            searchedFor === filter
                ? (searchResults ??
                   []).filter(p => !friendNames.has(p.username.toLowerCase()) && !pending.has(p.username.toLowerCase()))
                : [];
        section('Players', others.length);
        if (searchNote !== null) {
            socialList.append(note(searchNote));
            return;
        }
        if (searchedFor !== filter) {
            socialList.append(note('Searching...'));
            return;
        }
        for (const p of others)
            socialList.append(actionRow(p, p.online ? 'Online' : 'Offline', p.online ? colors.good : colors.dim, [
                {label : 'Add', style : 'primary', action : 'request', done : `Friend request sent to ${p.username}.`}
            ]));
        if (others.length === 0) socialList.append(note('No other players match that name.'));
    }

    async function stop(account: Account) {
        if (!stopArmed) {
            stopArmed = true;
            clearTimeout(disarmTimer);
            disarmTimer = window.setTimeout(() => {
                stopArmed = false;
                if (!shell.busy) refreshAccounts();
            }, 4000);
            await refreshAccounts();
            return;
        }
        stopArmed = false;
        clearTimeout(disarmTimer);
        shell.busy = true;
        setPlay('', 'STOPPING', false, `Closing ${account.displayName}'s game...`, '');
        try {
            await rpc('game.stop', {id : account.playerId});
            shell.showToast(`${account.displayName}'s game was closed.`);
        } catch (e) {
            shell.showToast("Couldn't close the game: " + messageOf(e));
        } finally {
            shell.busy = false;
            await refreshAccounts();
        }
    }

    async function play() {
        if (shell.busy) return;
        snapshot = await rpc<Snapshot>('session.snapshot');
        const account = selectedAccount();
        if (!account) return;
        const id = account.playerId;
        const season = pickedSeason();
        if (account.inGame) {
            await stop(account);
            return;
        }
        if (isPb(season)) return;
        if (!(season.installed && season.access && account.canSignInSilently)) {
            await seasonAction(account);
            return;
        }
        if (!account.canSignInSilently) {
            shell.showLogin(false, id);
            return;
        }
        if (await shell.checkForUpdate()) {
            shell.showUpdatePrompt();
            return;
        }
        const slGame = season.id === SL_ID ? snapshot?.seasonGames?.[SL_ID] : undefined;
        if (slGame?.vulkanOffered && !slGame.vulkanAsked) {
            const vulkan = !(await graphicsDialog.ask());
            try {
                snapshot = await rpc<Snapshot>('seasons.settings.update', {season : SL_ID, vulkan, vulkanAsked : true});
            } catch (e) {
                shell.showToast(messageOf(e));
                return;
            }
        }

        shell.busy = true;
        switcher.disabled = true;
        seasonList.style.pointerEvents = 'none';
        setPlay('', 'LAUNCHING', false, 'Checking your account', '');
        show(launchProgress.el, true);
        let needsSignIn = false;
        const offStep = on('play.step', s => {
            launchTitle.textContent = s.title;
            launchDetail.textContent = s.detail;
        });
        const offProfile = on('play.profile', (p: Profile) => showProfile(p));
        try {
            const result = await rpc<{displayName : string; texturesRemoved?: number;}>(
                'seasons.play', {id, season : season.id});
            if (result.texturesRemoved)
                shell.showToast('Damaged textures removed. Repair to get them back.', {
                    label : 'Repair',
                    run : () => shell.showGameSetup(true, true, {season : season.id, name : season.name})
                });
            else
                shell.showToast(`${result.displayName} connected.`);
            store(LAST_PLAYED, season.id);
        } catch (e) {
            if (kindOf(e) === 'loginRequired')
                needsSignIn = true;
            else if (isCanceled(e))
                shell.showToast('The launch was cancelled or timed out. Try again.');
            else if (messageOf(e) === REPAIR_MESSAGE)
                shell.showToast(REPAIR_MESSAGE, {
                    label : 'Repair',
                    run : () => shell.showGameSetup(true, true, {season : season.id, name : season.name})
                });
            else if (messageOf(e) === SETTINGS_BLOCKED_MESSAGE)
                shell.showToast(SETTINGS_BLOCKED_MESSAGE, {
                    label : 'Help',
                    run : () => { void rpc('shell.openWebsite', {path : '/help#settings-blocked'}); }
                });
            else if (messageOf(e) === CLOCK_MESSAGE)
                shell.showToast(CLOCK_MESSAGE,
                                {label : 'Open Date & time', run : () => { void rpc('shell.openDateTime'); }});
            else if (RUNTIME_MESSAGES.has(messageOf(e))) {
                const need = RUNTIME_MESSAGES.get(messageOf(e))!;
                shell.showToast(
                    messageOf(e),
                    {label : need.label, run : () => { void rpc('shell.openRuntime', {runtime : need.runtime}); }});
            } else if (messageOf(e) === RUNTIME_OTHER_MESSAGE)
                shell.showToast(
                    RUNTIME_OTHER_MESSAGE,
                    {label : 'Help', run : () => { void rpc('shell.openWebsite', {path : '/help#runtime'}); }});
            else if (messageOf(e) === SMART_APP_CONTROL_MESSAGE)
                shell.showToast(SMART_APP_CONTROL_MESSAGE,
                                {label : 'Open settings', run : () => { void rpc('shell.openAppControl'); }});
            else
                shell.showToast(messageOf(e));
        } finally {
            offStep();
            offProfile();
            shell.busy = false;
            show(launchProgress.el, false);
            switcher.disabled = false;
            seasonList.style.pointerEvents = '';
            if (!disposed) await refreshAccounts();
        }
        if (needsSignIn) shell.showLogin(false, id);
    }
    playButton.onclick = () => play();

    async function updateOutbreak(steam?: SteamSignIn) {
        if (outbreakCall) return;
        outbreakPercent = null;
        const offProgress = on('outbreak.progress', p => {
            if (p.fraction != null && /^Downloading/.test(p.stage)) outbreakPercent = Math.floor(p.fraction * 100);
            if (steamDialog.isOpen && /^(Downloading|Checking|Converting)/.test(p.stage)) steamDialog.started();
            renderOutbreakLine();
        });
        const offAsk = steam ? [on('steam.prompt', p => steamDialog.ask(p.kind, p.email, p.retry)), on('steam.qr', q => steamDialog.qr(q.rows))] : [];
        let askSteam = false;
        const call = rpc<{result : string}>('outbreak.install', steam ? {steam : true, ...steam} : {});
        outbreakCall = call;
        renderOutbreakLine();
        try {
            const result = await call;
            if (result.result === 'steam')
                askSteam = !!steam;
            else {
                steamDialog.close();
                shell.showToast('Outbreak is ready.');
            }
        } catch (e) {
            if (isCanceled(e))
                steamDialog.close();
            else if (steamDialog.isOpen)
                steamDialog.error(messageOf(e));
            else if (steam)
                shell.showToast(messageOf(e));
        } finally {
            offProgress();
            offAsk.forEach(off => off());
            outbreakCall = null;
            outbreakPercent = null;
            if (!disposed) await refreshAccounts();
        }
        if (askSteam && !disposed) steamDialog.open();
    }
    outbreakGet.onclick = () => {
        if (!outbreakCall) steamDialog.open();
    };

    function openGear() {
        const which = pickedTarget();
        const game = snapshot ? gameOf(snapshot, which) : null;
        gearTitle.textContent = tracked(which.season ? which.name.toUpperCase() + '  ·  GAME FILES' : 'GAME FILES');
        sizeValue.textContent = SIZE_INFO[parseSize(game?.downloadSize)].name;
        showMouse(game?.mouseMultiplier ?? null);
        showFps(game?.fpsLimit ?? null);
        showDisplay(game?.windowMode ?? null, game?.resolution ?? null);
        showVulkan(which);
        show(moveGameItem, !!which.season);
        show(gearMenu, true);
        openModal(gearMenu, closeGear);
        gearMenu.animate([ {opacity : 0}, {opacity : 1} ], {duration : 150});
        (sizeItem as HTMLElement).focus();
    }
    function closeGear() {
        if (gearMenu.classList.contains('hidden')) return;
        const now = document.activeElement;
        if (now === mouse.input || now === fps.input) (now as HTMLElement).blur();
        const refused = mouse.box.classList.contains('invalid') ? 'Multiplier not saved. Use 0.001 to 0.1.'
                        : fps.box.classList.contains('invalid') ? 'FPS limit not saved. Use 30 to 1000.'
                                                                : null;
        show(gearMenu, false);
        closeModal(gearMenu);
        if (refused) shell.showToast(refused);
    }
    gearButton.onclick = () => openGear();
    gearClose.onclick = () => closeGear();

    gearMenu.addEventListener('mousedown', e => {
        if (e.target === gearMenu) closeGear();
    });
    const onEscape = (e: KeyboardEvent) => {
        if (e.key !== 'Escape') return;
        if (sizeOverlay) {
            sizeOverlay.close();
            return;
        }
        if (serversOpen()) openServers(false);
    };
    document.addEventListener('keydown', onEscape);
    let sizeOverlay: {close(): void}|null = null;
    function openSize() {
        const view = sizeView({
            embedded : true,
            target : pickedTarget(),
            onClose : () => {
                view.el.remove();
                view.dispose?.();
                sizeOverlay = null;
                if (!disposed) refreshAccounts();
            },
        });
        sizeOverlay = {close : () => view.close()};
        el.append(view.el);
        return view;
    }
    const notWhileBusy = (run: () => void) => () => {
        closeGear();
        if (shell.busy || selectedAccount()?.inGame) {
            shell.showToast(shell.busy ? 'Wait for the launch to finish first.' : 'Close the game first.');
            return;
        }
        run();
    };
    sizeItem.onclick = notWhileBusy(() => { openSize(); });
    verifyGame.onclick = notWhileBusy(() => {
        const target = verifyTarget();
        if (target) shell.showGameSetup(true, true, target);
    });
    verifyItem.onclick = notWhileBusy(() => shell.showGameSetup(true, true, pickedTarget()));
    changeGameItem.onclick = notWhileBusy(() => shell.showGameSetup(true, false, pickedTarget()));
    moveGameItem.onclick = notWhileBusy(() => shell.showGameSetup(true, false, pickedTarget(), true));
    openGameItem.onclick = () => {
        closeGear();
        rpc('shell.openFolder', {which : 'game', ...seasonParam(pickedTarget())})
            .catch(e => shell.showToast(messageOf(e)));
    };
    uninstallItem.onclick = notWhileBusy(() => {
        closeGear();
        void uninstallGameFiles(pickedTarget());
    });
    tooltip(openGameItem, () => snapshot ? gameOf(snapshot, pickedTarget()).gamePath || null : null);

    const offExited =
        on('game.exited', async (g: {displayName: string; released : boolean; exitCode?: string | null}) => {
            if (!shell.busy)
                shell.showToast(g.exitCode ? `${g.displayName}'s game closed (code ${g.exitCode}).`
                                           : `${g.displayName}'s game closed.`);
            if (!shell.busy && !disposed) await refreshAccounts();
        });

    async function loadSettings() {
        const snap = snapshot ?? await rpc<Snapshot>('session.snapshot');
        const installed = shell.info.installed;
        instancesText.textContent = snap.instances;
        showVerifyTarget();
        showToggles(snap);
        startupToggle.disabled = !installed;
        startupText.textContent = installed ? 'Open RWND quietly in the tray when you sign in to Windows.'
                                            : 'Available in the installed launcher.';
        versionText.textContent = 'RWND v' + shell.info.version;
        updateText.textContent = installed
                                     ? 'Updates install when RWND starts, and RWND checks every 10 minutes while open.'
                                     : 'Development build: automatic updates are off.';
        updateButton.disabled = !installed;
        installText.textContent = shell.info.installDirectory;
        show(uninstallRow, true);
        overlayKey.show();
        startupToggle.checked = false;
        if (installed)
            rpc<{enabled : boolean}>('startup.get').then(s => { startupToggle.checked = s.enabled; }, () => {});
    }
    function showToggles(snap: Snapshot) {
        friendToggle.checked = snap.prefs.friendNotifications;
        messageToggle.checked = snap.prefs.messageNotifications ?? true;
        trayToggle.checked = snap.prefs.keepInTray;
        updateToggle.checked = snap.prefs.updateNotifications;
    }

    function showMouse(value: number|null) {
        mouse.input.value = value === null ? '0.02' : String(Number(value.toFixed(6)));
        mouseHint.textContent = 'Default 0.02';
        mouseHint.style.color = '';
        mouse.box.classList.remove('invalid');
    }
    const mouseValid = (text: string) =>
        /^\d*\.?\d+$/.test(text) && !/\.\d{7,}$/.test(text) && Number(text) >= 0.001 && Number(text) <= 0.1;
    async function saveMouse(text: string) {
        text = text.trim();
        if (!mouseValid(text)) {
            mouseHint.textContent = 'Use 0.001 to 0.1';
            mouseHint.style.color = 'var(--bad)';
            mouse.box.classList.add('invalid');
            return;
        }
        try {
            const which = pickedTarget();
            snapshot = await rpc<Snapshot>(which.season ? 'seasons.settings.update' : 'prefs.update',
                                           {mouseMultiplier : text, ...seasonParam(which)});
            showMouse(gameOf(snapshot, which).mouseMultiplier);
        } catch (e) {
            mouseHint.textContent = messageOf(e);
            mouseHint.style.color = 'var(--bad)';
        }
    }
    mouse.input.addEventListener('change', () => saveMouse(mouse.input.value));
    mouse.input.addEventListener('keydown', e => {
        if (e.key === 'Enter') mouse.input.blur();
    });
    mouseReset.onclick = () => {
        mouse.input.value = '0.02';
        saveMouse('0.02');
    };

    function showFps(value: number|null) {
        const on = value !== null && value > 0;
        fpsToggle.checked = on;
        show(fps.box, on);
        if (on) fps.input.value = String(value);
        fpsHint.textContent = on ? '30 to 1000' : 'Off';
        fpsHint.style.color = '';
        fps.box.classList.remove('invalid');
    }
    async function saveFps(value: string) {
        try {
            const which = pickedTarget();
            snapshot = await rpc<Snapshot>(which.season ? 'seasons.settings.update' : 'prefs.update',
                                           {fpsLimit : value, ...seasonParam(which)});
            showFps(gameOf(snapshot, which).fpsLimit);
        } catch (e) {
            fpsHint.textContent = messageOf(e);
            fpsHint.style.color = 'var(--bad)';
        }
    }
    const fpsValid = (text: string) => /^\d{2,4}$/.test(text) && Number(text) >= 30 && Number(text) <= 1000;
    function setFps(on: boolean) {
        if (!on) {
            saveFps('0');
            return;
        }
        const text = fps.input.value.trim();
        saveFps(fpsValid(text) ? text : '144');
    }
    fps.input.addEventListener('change', () => {
        const text = fps.input.value.trim();
        if (!fpsValid(text)) {
            fpsHint.textContent = 'Use 30 to 1000';
            fpsHint.style.color = 'var(--bad)';
            fps.box.classList.add('invalid');
            return;
        }
        saveFps(text);
    });
    fps.input.addEventListener('keydown', e => {
        if (e.key === 'Enter') fps.input.blur();
    });

    const WINDOW_MODES: [ string, string ][] =
        [ [ '', 'Game setting' ], [ '0', 'Fullscreen' ], [ '2', 'Borderless' ], [ '1', 'Windowed' ] ];
    const RESOLUTIONS =
        [ '1280x720', '1366x768', '1600x900', '1920x1080', '2560x1080', '2560x1440', '3440x1440', '3840x2160' ];
    const options = (select: HTMLSelectElement, list: [ string, string ][], value: string) => {
        select.replaceChildren(...list.map(([ v, label ]) => h('option', {value : v}, label)));
        select.value = value;
    };
    function showDisplay(mode: number|null, resolution: string|null) {
        options(windowModeBox.select, WINDOW_MODES, mode === null ? '' : String(mode));
        const desktop =
            `${Math.round(screen.width * devicePixelRatio)}x${Math.round(screen.height * devicePixelRatio)}`;
        const sizes =
            [
                ...new Set([...RESOLUTIONS, desktop, ...(resolution && resolution !== '0x0' ? [ resolution ] : []) ])
            ].sort((a, b) => Number(a.split('x')[0]) - Number(b.split('x')[0]) ||
                             Number(a.split('x')[1]) - Number(b.split('x')[1]));
        options(resolutionBox.select,
                [
                    [ '', 'Game setting' ], [ '0x0', 'Desktop' ],
                    ...sizes.map(s => [s, s.replace('x', ' x ')] as [string, string])
                ],
                resolution ?? '');
    }
    async function saveDisplay(change: {windowMode?: string|null; resolution?: string | null}) {
        const which = pickedTarget();
        try {
            snapshot = await rpc<Snapshot>(which.season ? 'seasons.settings.update' : 'prefs.update',
                                           {...change, ...seasonParam(which)});
        } catch (e) {
            shell.showToast(messageOf(e));
        }
        if (snapshot) {
            const game = gameOf(snapshot, which);
            showDisplay(game.windowMode, game.resolution);
        }
    }
    windowModeBox.select.addEventListener(
        'change', () => { void saveDisplay({windowMode : windowModeBox.select.value || null}); });
    resolutionBox.select.addEventListener(
        'change', () => { void saveDisplay({resolution : resolutionBox.select.value || null}); });

    function showVulkan(which: GameTarget) {
        const game = which.season === SL_ID ? snapshot?.seasonGames?.[SL_ID] : undefined;
        vulkanToggle.checked = !!game?.vulkan;
        show(vulkanRow, !!game?.vulkanOffered);
    }
    async function saveVulkan(on: boolean) {
        try {
            snapshot = await rpc<Snapshot>('seasons.settings.update', {season : SL_ID, vulkan : on});
        } catch (e) {
            shell.showToast(messageOf(e));
        }
        showVulkan(pickedTarget());
    }

    async function saveToggles() {
        try {
            snapshot = await rpc<Snapshot>('prefs.update', {
                friendNotifications : friendToggle.checked,
                messageNotifications : messageToggle.checked,
                keepInTray : trayToggle.checked,
                updateNotifications : updateToggle.checked
            });
        } catch (e) {
            if (!isCanceled(e)) shell.showToast(messageOf(e));
            if (snapshot) showToggles(snapshot);
        }
    }

    async function setStartup(enabled: boolean) {
        try {
            startupToggle.checked = (await rpc<{enabled : boolean}>('startup.set', {enabled})).enabled;
        } catch (e) {
            startupToggle.checked =
                (await rpc<{enabled : boolean}>('startup.get').catch(() => ({enabled : !enabled}))).enabled;
            shell.showToast(e instanceof RpcError && e.kind === 'unauthorizedAccess'
                                ? "Windows didn't allow changing startup apps."
                                : messageOf(e));
        }
    }

    const openFolder =
        (which: string) => { rpc('shell.openFolder', {which}).catch(e => shell.showToast(messageOf(e))); };
    openInstances.onclick = () => openFolder('instances');
    openInstall.onclick = () => openFolder('install');
    updateButton.onclick = async () => {
        updateButton.disabled = true;
        updateText.textContent = 'Checking...';
        try {
            const release = await rpc<Release|null>('update.check');
            if (!release) {
                updateText.textContent = "You're on the latest version.";
                return;
            }
            updateText.textContent = `v${release.version} is available.`;
            shell.offerUpdate(release, false);
        } catch (e) {
            if (kindOf(e) !== 'canceled') updateText.textContent = "Couldn't check for updates: " + messageOf(e);
        } finally {
            updateButton.disabled = false;
        }
    };
    uninstall.onclick = () => { void picker.open(); };

    const hooks = {
        playFromTray : () => {
            const a = selectedAccount();
            if (!playButton.disabled && a && !a.inGame) play();
        },
        signOutFromTray : () => signOut(),
        showFriends : () => {
            selectTab(false);
            setSocialTab(false);
            searchInput.value = '';
            renderSocial();
            queueSearch();
        },
        openSettings : () => {
            checkNav('settings');
            showPage(settingsPage);
        },
        showMessages : (name?: string) => openMessages(name),
    };
    shell.home = hooks;
    const runningTimer = window.setInterval(() => {
        if (!shell.busy) refreshAccounts();
    }, 2000);
    const socialTimer = window.setInterval(() => {
        loadSocial();
        loadServers();
        loadSeasons();
    }, 30_000);
    const motdTimer = window.setInterval(() => { void loadMotd(); }, 120_000);

    selectTab(false);
    setSocialTab(false);
    const ready = (async () => {
        snapshot = await rpc<Snapshot>('session.snapshot');
        if (disposed) return;
        seasons = offlineSeasons();
        seasonPick = shell.homeSeason ?? autoSeason();
        await refreshAccounts();
        if (openSettingsFirst) hooks.openSettings();
        renderSeasons();
        await Promise.all([ loadNews(), loadProfile(), loadSocial(), loadServers(), loadSeasons(), loadMotd() ]);
    })();

    return {
        el,
        ready,
        dispose() {
            disposed = true;
            document.removeEventListener('keydown', onEscape);
            overlayKey.dispose();
            addons.dispose();
            document.removeEventListener('mousedown', onServersOutside);
            clearInterval(runningTimer);
            clearInterval(socialTimer);
            clearInterval(motdTimer);
            clearTimeout(searchTimer);
            clearTimeout(disarmTimer);
            offExited();
            media.dispose();
            ambient.dispose();
            messages.dispose();
            if (shell.home === hooks) shell.home = undefined;
        },
        showSample(profile, news, sampleFriends, samplePresence) {
            showProfile(profile);
            const r = profile.rating;
            showLadderRow({
                position : 12,
                playerId : profile.id,
                displayName : profile.displayName,
                avatarUrl : null,
                level : profile.progression?.level ?? null,
                rating : r.rating,
                wins : r.wins,
                losses : r.losses,
                rank : r.rank,
                kills : 412,
                deaths : 298
            },
                          {season : 'SL1', ladder : 'shadowlegacy', items : []});
            void loadLadderRow(profile.id, profile.displayName);
            newsList.replaceChildren(...news.map(newsCard));
            friends = sampleFriends;
            presence = samplePresence;
            friendsNote = null;
            renderSocial();
        },
        async openAccountMenu() {
            await refreshAccounts();
            openMenu();
        },
        previewExtras(extras) { showExtras(extras); },
        previewOutbreakSteam() { steamDialog.previewSteam(); },
        previewGear(hover) { gearButton.classList.toggle('hover', hover); },
        previewGearMenu() { openGear(); },
        previewServersOpen() { openServers(true); },
        previewVote(title, question) { void voteDialog.ask({title, text : question || 'Pick the next season.'}); },
        previewGraphics() { void graphicsDialog.ask(); },
        previewUninstall(list, ticked, confirm) {
            checkNav('settings');
            showPage(settingsPage);
            picker.preview(list, ticked, confirm);
        },
        previewLaunchProgress(title, detail) {
            shell.busy = true;
            launchTitle.textContent = title;
            show(launchProgress.el, true);
            launchDetail.textContent = detail;
        },
        previewSize() { return openSize(); },
        previewMessages(state, open, history, draft) {
            messages.showSample(state, open, history, draft);
            renderSocial();
            if (open) openMessages();
        },
        previewOutbreakProgress() {
            shell.busy = true;
            outbreakCall = {cancel() {}};
            outbreakPercent = 41;
            shell.busy = false;
            renderOutbreakLine();
        },
        openSettings() {
            checkNav('settings');
            showPage(settingsPage);
        },
        openAddons,
        previewSeasonFullGear() { openGear(); },
        previewPbFiles(bytes) {
            previewPbFiles = true;
            pbBytes = bytes;
            render();
        },
        previewSeason(id) {
            if (seasons.some(s => s.id === id && (isPb(s) || s.access || s.canInstall || s.installed))) {
                seasonPick = id;
                renderSeasons();
                render();
                renderServers();
                renderOutbreakLine();
            }
        },
        previewLeaderboard(ladder) {
            openLeaderboard();
            if (ladder) board.showSample(ladder);
        },
        previewSkeletons() {
            friends = null;
            friendsNote = null;
            renderSocial();
            newsList.replaceChildren();
            void loadNews();
            statSkeleton(true);
            show(seasonChip, false);
        },
        previewMotd(m) {
            motd = m;
            motdHidden = '';
            motdPreview = true;
            renderMotd();
        },
        previewBlockedOpen() {
            blockedOpen = true;
            renderSocial();
        },
        previewAccount(change, armed = false) {
            previewPatch = s => {
                const a = s.accounts.find(x => x.playerId === s.selected);
                if (a) Object.assign(a, change.inGame ? {gameStartTicks : s.nowTicks - 47 * 600_000_000} : {}, change);
            };
            stopArmed = armed;
            void refreshAccounts();
        },
        previewNews(what) {
            if (what === 'empty') newsList.replaceChildren(emptyNews());
            if (what === 'error') newsList.replaceChildren(newsError());
            selectTab(true);
        },
        previewSearch(text, results) {
            searchInput.value = text;
            searchResults = results;
            searchedFor = text;
            renderSocial();
        },
        previewSocialTab(online, open = false) {
            requestsOpen = open;
            setSocialTab(online);
            renderSocial();
        },
        previewGearInvalid() {
            openGear();
            mouse.input.value = '2';
            void saveMouse('2');
            fpsToggle.checked = true;
            show(fps.box, true);
            fps.input.value = '5';
            fps.input.dispatchEvent(new Event('change'));
        },
        previewUninstallGame(name, text) { void uninstallGameDialog.ask({title : `Uninstall ${name}?`, text}); },
        previewLeaderboardError() {
            openLeaderboard();
            board.showSampleError();
        },
        previewMessagesPage() { openMessages(); },
    };
}
