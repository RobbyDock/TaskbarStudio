// Shared drawing parts. Every scene is a pure function of time, so each frame can be drawn on its own.
const Clamp = (V, A = 0, B = 1) => Math.min(B, Math.max(A, V));
const Mix = (A, B, K) => A + (B - A) * K;
const Smooth = K => K < 0.5 ? 4 * K ** 3 : 1 - (-2 * K + 2) ** 3 / 2;
const Out = K => 1 - (1 - K) ** 3;
const Ramp = (T, Start, Length = 0.4, Ease = Smooth) => Ease(Clamp((T - Start) / Length));
// Goes up at Start and down again at End.
const Pulse = (T, Start, End, Length = 0.35) => Ramp(T, Start, Length) - Ramp(T, End, Length);
// Follows a list of [time, value] points. A value may be a list of numbers.
function Follow(T, Points) {
    let Index = 0;
    while (Index < Points.length - 1 && Points[Index + 1][0] <= T) Index++;
    if (Index === Points.length - 1) return Points[Index][1];
    const [Start, From] = Points[Index], [End, To] = Points[Index + 1];
    const K = Smooth(Clamp((T - Start) / (End - Start)));
    return Array.isArray(From) ? From.map((V, N) => Mix(V, To[N], K)) : Mix(From, To, K);
}

const Box = (X, Y, W, H, Style = '', Content = '', Class = '') => `<div class="${Class}" style="position:absolute;left:${X}px;top:${Y}px;width:${W}px;height:${H}px;${Style}">${Content}</div>`;
const Glyph = (Code, Size = 16, Color = '#fff') => `<span class="glyph" style="font-size:${Size}px;color:${Color}">&#x${Code};</span>`;

const AppIcon = (Name, Size) => `<img class="app" src="icons/${Name}.png" style="width:${Size}px;height:${Size}px">`;
function FolderTile(Items, Size, Hover = 0) {
    const Gap = Size / 16, Pair = Items.length === 2, Small = Pair ? Size * 9 / 16 : (Size * 0.8 - Gap) / 2, Start = (Size - 2 * Small - Gap) / 2;
    const Cells = Items.slice(0, 4).map((Name, N) => {
        const Corner = N ? Size - Gap - Small : Gap, X = Pair ? Corner : Start + N % 2 * (Small + Gap), Y = Pair ? Corner : Start + Math.floor(N / 2) * (Small + Gap);
        return `<img src="icons/${Name}.png" style="position:absolute;left:${X}px;top:${Y}px;width:${Small}px;height:${Small}px">`;
    }).join('');
    return `<span class="tile" style="position:relative;width:${Size}px;height:${Size}px;border-radius:${Size * 0.22}px;background:rgba(255,255,255,${0.17 + 0.1 * Hover})">${Cells}</span>`;
}
// The icon of a shortcut without an icon of its own.
const SymbolTile = (Code, Size, Plate = '#f38064') => `<span style="display:grid;place-items:center;width:${Size}px;height:${Size}px;border-radius:${Size * 0.22}px;background:${Plate}">${Glyph(Code, Size * 0.62, '#111')}</span>`;
const StartIcon = Size => `<span class="start" style="width:${Size}px;height:${Size}px"><i></i><i></i><i></i><i></i></span>`;

const Wall = (Name, Opacity = 1) => Opacity > 0 ? `<img class="wall" src="walls/${Name}.jpg" style="opacity:${Opacity}">` : '';
// Fades from one wallpaper to the next at the given times.
function WallShow(T, Steps) {
    return Steps.map(([Start, Name], N) => {
        const Next = Steps[N + 1];
        if (Next && T > Next[0] + 0.7) return '';
        return Wall(Name, N ? Ramp(T, Start, 0.7) : 1);
    }).join('');
}

const Pitch = 40, Pad = 8;
// Taskbar. Show is 1 when it is in place and 0 when it is outside the display.
function Bar(W, H, Edge, Show, O = {}) {
    if (Show <= 0) return '';
    const Vertical = Edge === 'left' || Edge === 'right', Thick = O.Thick || 48, Away = -Thick * (1 - Show);
    const Length = Vertical ? H : W;
    const Place = Vertical ? `top:0;height:${H}px;width:${Thick}px;${Edge}:${Away}px` : `left:0;width:${W}px;height:${Thick}px;${Edge}:${Away}px`;
    const Inner = { left: 'right', right: 'left', top: 'bottom', bottom: 'top' }[Edge];
    const Ink = O.Light ? '#1b1b1f' : '#fff';
    const Items = [{ Html: StartIcon(20) }, { Html: Glyph('E721', 18, Ink) }, ...(O.Items || [])];
    let At = Pad, Body = '';
    for (const Item of Items) {
        const Size = Pitch * (Item.Grow ?? 1);
        const Side = Vertical ? `left:0;width:${Thick}px;top:${At}px;height:${Size}px` : `top:0;height:${Thick}px;left:${At}px;width:${Size}px`;
        const Hover = Item.Hover ? `<b style="opacity:${Item.Hover}"></b>` : '';
        const Dot = Item.Open ? `<u class="${Edge}" style="${Item.Active ? 'background:' + (O.Accent || '#f38064') + ';' : ''}"></u>` : '';
        Body += `<div class="slot" style="${Side};opacity:${Item.Opacity ?? 1}">${Hover}${Item.Html}${Dot}</div>`;
        At += Size;
    }
    if (O.Shelf?.length) {
        // Windows that were put away sit behind a thin line.
        const Side = (Start, Size) => Vertical ? `left:0;width:${Thick}px;top:${Start}px;height:${Size}px` : `top:0;height:${Thick}px;left:${Start}px;width:${Size}px`;
        Body += `<div style="position:absolute;${Vertical ? `left:12px;width:24px;top:${At + 4}px;height:1px` : `top:12px;height:24px;left:${At + 4}px;width:1px`};background:rgba(255,255,255,.3);opacity:${O.Shelf[0].Show ?? 1}"></div>`;
        At += 9;
        for (const Item of O.Shelf) {
            const Slot = Item.Slot > 0 ? `<b style="width:32px;height:32px;opacity:${Item.Slot};background:${O.Accent || '#f38064'}66;border:1px solid ${O.Accent || '#f38064'}"></b>` : '';
            Body += `<div class="slot" style="${Side(At, Pitch)};opacity:${Item.Show ?? 1}">${Item.Hover ? `<b style="opacity:${Item.Hover}"></b>` : ''}${Slot}${Item.Html || ''}</div>`;
            At += Pitch;
        }
    }
    const Tint = O.Tint ? `<div class="fill" style="background:${O.Tint};opacity:${0.24 * (O.TintLevel ?? 1)}"></div>` : '';
    let Light = '';
    if (O.LightLevel != null && (O.LightFade ?? 1) > 0) {
        const Color = O.LightColor || '#f38064', Lit = Length * O.LightLevel, Angle = `to ${Edge}`;
        const Part = (Size, Css) => Vertical ? `<div style="position:absolute;${Inner}:0;bottom:0;height:${Size}px;${Css}"></div>` : `<div style="position:absolute;${Inner}:0;left:0;width:${Size}px;${Css}"></div>`;
        const Deep = Vertical ? 'width' : 'height';
        // The same proportions as in the app. Power is the intensity.
        const Power = O.LightPower ?? 0.45, Reach = 4 + 28 * Power;
        Light = `<div class="fill" style="opacity:${O.LightFade ?? 1}">${Part(Length, `${Deep}:2px;background:${Color};opacity:.18`)}${Part(Lit, `${Deep}:${Reach}px;background:linear-gradient(${Angle},${Color},color-mix(in srgb,${Color} 25%,transparent) 50%,transparent);opacity:${0.6 * Power}`)}${Part(Lit, `${Deep}:2px;background:${Color};opacity:${Math.min(0.95, 0.35 + 1.5 * Power)}`)}</div>`;
    }
    const Readings = (O.Strip || []).map(([Label, Value]) => `<span class="reading" style="${Vertical ? 'height:34px;width:100%' : 'width:44px'}"><small>${Label}</small><strong>${Value}</strong></span>`).join('');
    const Strip = Readings ? `<div class="strip" style="flex-direction:${Vertical ? 'column' : 'row'};opacity:${O.StripFade ?? 1}">${Readings}</div>` : '';
    const Codes = O.Signs || [Vertical ? (Edge === 'left' ? 'E76C' : 'E76B') : 'E70E', 'E701', 'E767'];
    const Signs = `<div style="display:flex;flex-direction:${Vertical ? 'column' : 'row'};border-radius:4px;background:rgba(255,255,255,${0.1 * (O.SignsHover || 0)})">${Codes.map((Code, N) => `<span style="display:grid;place-items:center;width:28px;height:28px">${Glyph(Code, N || Codes.length === 1 ? 15 : 11, Ink)}</span>`).join('')}</div>`;
    const Clock = `<div class="clock" style="${Vertical ? 'text-align:center' : ''}">${O.Time || '9:41'}<br>${Vertical ? '22/12' : '22/12/2026'}</div>`;
    const Tray = `<div class="tray" style="${Vertical ? 'bottom:12px;left:0;right:0;flex-direction:column' : 'right:14px;top:0;bottom:0;flex-direction:row'}">${Strip}${O.Media ? MediaTile(Vertical, O.Media, Ink) : ''}${O.NoTray ? '' : Signs + Clock}</div>`;
    return `<div class="bar ${O.Light ? 'light' : ''}" style="${Place};border-${Inner}:1px solid rgba(255,255,255,.09)">${Tint}${Body}${Tray}${Light}</div>`;
}
// Middle of an icon on a taskbar. The index includes the Start and search buttons.
const SlotAt = Index => Pad + Pitch * Index + Pitch / 2;

// A picture of a real window.
const Window = (File, X, Y, W, H, Show = 1, Scale = 1) => Show > 0 ? `<div class="window" style="left:${X}px;top:${Y}px;width:${W}px;height:${H}px;opacity:${Show};transform:scale(${Mix(0.94, 1, Show)})"><img src="${File}" style="width:${W / Scale}px"></div>` : '';

// What is playing, on a taskbar. Next goes to 1 while the song changes.
const Songs = [['Night Drive', 'Paper Lanterns', '#ffd28a,#f38064 38%,#8a3ffc 75%,#24114d', 227], ['Blue Hour', 'North Pier', '#c8fff4,#39b7d8 38%,#1f5fd0 72%,#0b1440', 198]];
const CoverArt = (Song, Size) => `<span style="position:absolute;inset:0;width:${Size}px;height:${Size}px;border-radius:${Math.max(4, Size * 0.07)}px;background:radial-gradient(circle at 30% 25%,${Songs[Song][2]})"></span>`;
const Covers = (Next, Size) => `<span style="position:relative;display:block;flex:none;width:${Size}px;height:${Size}px">${CoverArt(0, Size)}<span style="opacity:${Next}">${CoverArt(1, Size)}</span></span>`;
function MediaTile(Vertical, M, Ink) {
    const Cell = (Content, Hot) => `<span style="display:grid;place-items:center;flex:none;${Vertical ? 'width:40px;height:34px' : 'width:30px;height:40px'};border-radius:4px;background:rgba(255,255,255,${0.1 * (Hot || 0)})">${Content}</span>`;
    const Song = Songs[(M.Next || 0) > 0.5 ? 1 : 0];
    const Text = Vertical ? '' : `<span style="width:104px;padding-left:2px;line-height:15px;overflow:hidden;white-space:nowrap"><strong style="display:block;font-size:12px;font-weight:400">${Song[0]}</strong><small style="font-size:11px;opacity:.7">${Song[1]}</small></span>`;
    return `<div style="display:flex;align-items:center;flex-direction:${Vertical ? 'column' : 'row'};border-radius:4px;background:rgba(255,255,255,.07);opacity:${M.Show ?? 1};${Vertical ? '' : 'height:40px;padding-left:6px;gap:6px'}">${Vertical ? Cell(Covers(M.Next || 0, 26), M.Hover) : Covers(M.Next || 0, 26) + Text}${Cell(Glyph(M.Playing === false ? 'E768' : 'E769', 14, Ink))}${Cell(Glyph('E893', 14, Ink))}</div>`;
}

const Line = (X, Y, W, Part, Color = '#f38064') => Box(X, Y + 8, W, 4, 'border-radius:2px;background:#77777d') + Box(X, Y + 8, W * Part, 4, `border-radius:2px;background:${Color}`) + Box(X + W * Part - 9, Y + 1, 18, 18, `border-radius:50%;background:${Color};border:4px solid #45454a`);
const Label = (X, Y, W, Size, Content, Style = '') => Box(X, Y, W, Size * 1.4, `font-size:${Size}px;line-height:${Size * 1.4}px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;${Style}`, Content);
const Sign = (X, Y, Code, Size = 16, Color = '#fff', Area = 32) => Box(X, Y, Area, Area, 'display:grid;place-items:center', Glyph(Code, Size, Color));
// A panel that slides out from behind the taskbar at the given side.
function Slider(Edge, W, H, Panel, Show, Content) {
    if (Show <= 0) return '';
    const [X, Y, PW, PH] = Panel, Clip = { left: [48, 0, W - 48, H], right: [0, 0, W - 48, H], bottom: [0, 0, W, H - 48] }[Edge];
    const Away = 1 - Show, Move = { left: [-(X + PW - 48) * Away, 0], right: [(W - 48 - X) * Away, 0], bottom: [0, (H - 48 - Y) * Away] }[Edge];
    return Box(...Clip, 'overflow:hidden', Box(X - Clip[0], Y - Clip[1], PW, PH, `transform:translate(${Move[0]}px,${Move[1]}px)`, Content, 'flyout'));
}
function MediaCard(Next, Seconds, O = {}) {
    const [Title, Artist, , Length] = Songs[Next > 0.5 ? 1 : 0], Clock = S => `${Math.floor(S / 60)}:${String(Math.floor(S % 60)).padStart(2, '0')}`;
    return Box(16, 16, 84, 84, '', Covers(Next, 84)) + Label(116, 16, 200, 14, Title, 'font-weight:600') + Label(116, 37, 200, 12, Artist, 'color:#c5c5c5')
        + Sign(106, 65, 'E892', 16, '#fff', 36) + Box(148, 65, 36, 36, 'border-radius:50%;display:grid;place-items:center;background:#f38064', Glyph('E769', 16, '#111')) + Box(190, 65, 36, 36, `border-radius:4px;background:rgba(255,255,255,${0.09 * (O.Hot || 0)})`, '') + Sign(190, 65, 'E893', 16, '#fff', 36)
        + Label(16, 119, 40, 12, Clock(Seconds), 'color:#c5c5c5') + Line(64, 117, 208, Seconds / Length) + Label(284, 119, 40, 12, Clock(Length), 'color:#c5c5c5');
}
function QuickSettings(Volume) {
    const Tile = (N, Code, Name, On) => Box(24 + N % 3 * 106, 22 + Math.floor(N / 3) * 88, 96, 48, `border-radius:5px;display:grid;place-items:center;background:${On ? '#f38064' : 'rgba(255,255,255,.07)'}`, Glyph(Code, 18, On ? '#111' : '#fff')) + Label(24 + N % 3 * 106, 74 + Math.floor(N / 3) * 88, 96, 12, Name, 'text-align:center');
    return [['E701', 'Home', 1], ['E702', 'Bluetooth', 1], ['E709', 'Airplane mode', 0], ['E708', 'Night light', 0], ['E776', 'Accessibility', 0], ['E727', 'Live captions', 0]].map(([Code, Name, On], N) => Tile(N, Code, Name, On)).join('')
        + Sign(20, 204, 'E706') + Line(64, 210, 260, 0.8) + Sign(20, 246, 'E767') + Line(64, 252, 260, Volume / 100);
}
// The volume of the speakers of one display.
const VolumeMeter = (X, Y, Device, Value, Show) => Show > 0 ? Box(X, Y, 236, 68, `opacity:${Show};transform:translateY(${(1 - Show) * 10}px)`, Label(16, 9, 204, 12, Device, 'color:#c5c5c5') + Sign(8, 30, Value > 50 ? 'E995' : 'E994') + Box(48, 44, 136, 4, 'border-radius:2px;background:#77777d') + Box(48, 44, 1.36 * Value, 4, 'border-radius:2px;background:#f38064') + Label(192, 37, 30, 14, Math.round(Value), 'text-align:right'), 'flyout') : '';
// A live picture of a window. The content fills W by H below the title.
const Preview = (X, Y, W, H, Icon, Title, Content, Show, Hot = 0) => Show > 0 ? Box(X, Y, W + 24, H + 52, `opacity:${Show};transform:scale(${Mix(0.96, 1, Show)})`, Box(3, 3, W + 16, H + 44, `border-radius:4px;background:rgba(255,255,255,${0.07 * Hot})`) + Box(12, 12, 16, 16, '', AppIcon(Icon, 16)) + Label(36, 10, W - 50, 14, Title, 'color:#ddd') + (Hot ? Sign(W - 10, 4, 'E8BB', 10) : '') + Box(12, 40, W, H, 'border-radius:4px;overflow:hidden', Content), 'flyout') : '';
// A photo app window. The picture in it is a wallpaper.
const PhotoWindow = (W, H, Name, Wallpaper) => Box(0, 0, W, H, 'background:#202022', Box(10, 8, 16, 16, '', AppIcon('Photos', 16)) + Label(34, 7, W - 120, 12, Name) + Sign(W - 98, 0, 'E921', 9) + Sign(W - 66, 0, 'E922', 9) + Sign(W - 34, 0, 'E8BB', 9) + Box(0, 32, W, H - 32, 'overflow:hidden', `<img src="walls/${Wallpaper}.jpg" style="width:100%;height:100%;object-fit:cover">`));

// An essay and an article, drawn 480 px wide and scaled to W.
const Scaled = (W, H, Base, Content) => Box(0, 0, Base, H * Base / W, `transform:scale(${W / Base});transform-origin:0 0;overflow:hidden`, Content);
const Buttons = (W, Ink) => Sign(W - 108, 0, 'E921', 10, Ink, 34) + Sign(W - 72, 0, 'E922', 10, Ink, 34) + Sign(W - 36, 0, 'E8BB', 10, Ink, 34);
const Essay = (W, H, Words = 1) => {
    const Lines = ['Long before cars and trains, the Romans built a network of roads that', 'tied their whole empire together. Soldiers, traders and letters could', 'cross hundreds of miles in days instead of weeks.', '', 'The roads were built in layers. Large stones went at the bottom,', 'gravel in the middle and flat paving stones on top. Ditches on both', 'sides kept the rain away, so many of them can still be seen today.', '', 'Towns grew where two roads met, and some of those towns are'];
    let Left = Math.floor(Lines.join('').length * Words);
    const Text = Lines.map(Line => { const Part = Line.slice(0, Math.max(0, Left)); Left -= Line.length; return `<div style="height:19px">${Part}${Part.length && Left <= 0 && Left > -Line.length ? '<span style="border-left:1.5px solid #111;margin-left:1px"></span>' : ''}</div>`; }).join('');
    return Scaled(W, H, 480, `<div style="position:absolute;inset:0;background:#e9e9ec;color:#222">` + Box(0, 0, 480, 34, 'background:#f6f6f8', Box(11, 9, 16, 16, '', AppIcon('Word', 16)) + Label(35, 8, 260, 12, 'History essay')) + Buttons(480, '#222')
        + Box(0, 34, 480, 28, 'background:#f6f6f8', ['File', 'Home', 'Insert', 'Layout', 'Review', 'View'].map((Name, N) => Label(14 + N * 56, 5, 54, 12, Name, N === 1 ? 'font-weight:600;color:#185abd' : 'color:#444')).join(''))
        + Box(8, 64, 464, 34, 'background:#fff;border-radius:6px;box-shadow:0 1px 3px rgba(0,0,0,.18);color:#333', Label(14, 8, 90, 12, 'Aptos') + Label(100, 8, 30, 12, '12') + Label(150, 7, 20, 14, '<b>B</b>') + Label(180, 7, 20, 14, '<i>I</i>') + Label(210, 7, 20, 14, '<u>U</u>') + ['E8E4', 'E8E3', 'E8E2', 'E8FD'].map((Code, N) => Sign(246 + N * 32, 1, Code, 14, '#333')).join(''))
        + Box(34, 112, 412, 900, 'background:#fff;box-shadow:0 1px 4px rgba(0,0,0,.2);padding:30px 34px;font-size:11.5px;line-height:19px;white-space:nowrap', `<div style="font-size:21px;font-weight:600;line-height:28px;margin-bottom:12px">Life along the Roman roads</div>${Text}`) + '</div>');
};
const Road = `<svg width="432" height="128" viewBox="0 0 432 128" style="display:block"><defs><linearGradient id="Sky" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#f9c98b"/><stop offset="1" stop-color="#fbe9cf"/></linearGradient></defs><rect width="432" height="128" fill="url(#Sky)"/><circle cx="318" cy="44" r="17" fill="#fff4dc"/><path d="M0 70Q70 40 150 64T300 58T432 66V128H0z" fill="#a9b58a"/><path d="M0 88Q110 66 220 82T432 80V128H0z" fill="#7f9465"/><path d="M196 128L222 82H230L280 128z" fill="#d9ccb4"/><path d="M206 118H269M213 106H256M218 96H245M222 88H236" stroke="#a89a80" stroke-width="2"/><g fill="#4c6547"><ellipse cx="176" cy="80" rx="5" ry="19"/><ellipse cx="160" cy="88" rx="6" ry="24"/><ellipse cx="292" cy="82" rx="5" ry="19"/><ellipse cx="312" cy="90" rx="6" ry="25"/></g></svg>`;
const Article = (W, H) => Scaled(W, H, 480, `<div style="position:absolute;inset:0;background:#fff;color:#222">` + Box(0, 0, 480, 34, 'background:#e4e7ec', Box(8, 6, 206, 28, 'background:#fff;border-radius:7px 7px 0 0', Sign(6, 2, 'E774', 12, '#555', 24) + Label(34, 6, 140, 11.5, 'Roman roads') + Sign(178, 2, 'E8BB', 8, '#555', 24)) + Sign(218, 6, 'E710', 11, '#555', 24)) + Buttons(480, '#222')
    + Box(0, 34, 480, 34, 'border-bottom:1px solid #e3e3e6', Sign(6, 2, 'E72B', 12, '#444', 30) + Sign(36, 2, 'E72C', 12, '#444', 30) + Box(76, 5, 352, 24, 'border-radius:12px;background:#f0f1f4;color:#444', Sign(6, 0, 'E72E', 10, '#555', 24) + Label(32, 4, 280, 11.5, 'encyclopedia.example/roman-roads')) + Sign(440, 2, 'E712', 13, '#444', 30))
    + Label(24, 80, 430, 24, 'Roman roads', 'font-weight:600') + Label(24, 116, 430, 11.5, 'History &nbsp;·&nbsp; 6 minute read', 'color:#777') + Box(24, 142, 432, 128, 'border-radius:6px;overflow:hidden', Road)
    + Box(24, 284, 432, 400, 'font-size:12.5px;line-height:20px', 'At its height the empire had more than 50,000 miles of paved roads. They ran as straight as the land allowed, and milestones told travelers how far they still had to go.<br><br><b style="font-size:15px">How they were built</b><br>Workers dug a trench, filled it with stones and gravel, and finished it with fitted slabs that sloped to the sides.') + '</div>');
// A window with drawn content.
const Drawn = (X, Y, W, H, Show, Content) => Show > 0 ? Box(X, Y, W, H, `opacity:${Show};transform:scale(${Mix(0.94, 1, Show)})`, Content, 'window') : '';

const MenuRow = 34;
function Menu(X, Y, W, Rows, O = {}) {
    if ((O.Show ?? 1) <= 0) return '';
    let At = 5, Body = '';
    for (const Row of Rows) {
        if (!Row) { Body += Box(0, At + 3, W, 1, 'background:rgba(255,255,255,.09)'); At += 7; continue; }
        const [Code, Text, More] = Row, Hot = O.Hot === Text ? O.Heat ?? 1 : 0;
        Body += Box(5, At, W - 10, MenuRow - 2, `border-radius:5px;background:rgba(255,255,255,${0.085 * Hot})`, `<span class="row">${Code ? Glyph(Code, 16) : '<span style="width:16px"></span>'}<em>${Text}</em>${More ? Glyph('E974', 11, '#bbb') : ''}</span>`);
        At += MenuRow;
    }
    return Box(X, Y, W, At + 4, `opacity:${O.Show ?? 1};transform:translateY(${(1 - (O.Show ?? 1)) * 10}px)`, Body, 'flyout');
}

function FolderPanel(X, Y, Name, Items, O = {}) {
    const Show = O.Show ?? 1;
    if (Show <= 0) return '';
    const Rows = Math.ceil(Items.length / 3), W = 312, H = 60 + Rows * 84 + (O.Hint ? 44 : 0), Edge = 48;
    const Body = Items.map((Item, N) => {
        const Hot = O.Hot === Item ? O.Heat ?? 1 : 0;
        return Box(12 + N % 3 * 96, 48 + Math.floor(N / 3) * 84, 96, 84, '',
            `<i style="position:absolute;inset:3px;border-radius:6px;background:rgba(255,255,255,${0.07 * Hot})"></i><span class="cell">${AppIcon(Item, 32)}<em>${Item}</em></span>${O.Open === Item ? '<u style="position:absolute;left:40px;bottom:5px;width:16px;height:3px;border-radius:2px;background:#f38064"></u>' : ''}`);
    }).join('');
    const Hint = O.Hint ? Box(20, H - 52, 272, 40, 'font-size:12px;line-height:16px;color:#a9a9a9', 'Drag the folder\'s button on the taskbar to put it between your icons.') : '';
    const Tool = (Left, Code) => Box(Left, 12, 32, 32, 'display:grid;place-items:center', Glyph(Code, 14, '#ccc'));
    // It slides out from behind the taskbar.
    return Box(Edge, 0, 912, 700, 'overflow:hidden', Box(X - Edge, Y, W, H, `transform:translateX(${(Show - 1) * (X - Edge + W + 20)}px)`, `${Box(24, 16, 200, 22, 'font-weight:600;font-size:14px', Name)}${Tool(232, 'E710')}${Tool(268, 'E712')}${Body}${Hint}`, 'flyout'));
}

function Picker(X, Y, Rows, O = {}) {
    if ((O.Show ?? 1) <= 0) return '';
    const Body = Rows.map((Name, N) => Box(8, 58 + N * 40, 304, 38, `border-radius:5px;background:rgba(255,255,255,${O.Hot === Name ? 0.07 : 0})`,
        `<span class="row" style="padding-left:14px">${AppIcon(Name, 24)}<em>${Name}</em><span style="opacity:${O.Checks?.[Name] || 0};transform:scale(${Mix(0.4, 1, O.Checks?.[Name] || 0)})">${Glyph('E73E', 14)}</span></span>`)).join('');
    const Foot = (Left, Code, Text) => Box(Left, 396, 144, 32, 'border-radius:4px;background:rgba(255,255,255,.06)', `<span class="row" style="justify-content:center;gap:8px;padding:0">${Glyph(Code, 14)}<em style="flex:none">${Text}</em></span>`);
    return Box(X, Y, 320, 440, `opacity:${O.Show ?? 1};transform:translateX(${(1 - (O.Show ?? 1)) * -14}px)`,
        `${Box(12, 12, 32, 32, 'display:grid;place-items:center', Glyph('E72B', 14))}${Box(52, 12, 256, 32, `box-sizing:border-box;border:1px solid ${O.Accent || '#f38064'};border-radius:5px;background:#1f1f22;padding:6px 10px;font-size:13px;color:#9b9b9b`, 'Find an app or type a web address')}${Body}${Foot(12, 'E8A5', 'Choose a file')}${Foot(164, 'E8B7', 'Choose a folder')}`, 'flyout');
}

// Press goes to 1 while the button is down.
function Cursor(X, Y, Press = 0, Opacity = 1) {
    const Ring = Press > 0 ? Box(X - 17, Y - 17, 34, 34, `border-radius:50%;border:2px solid rgba(255,255,255,${0.75 * Press});box-sizing:border-box;transform:scale(${Mix(0.5, 1, Press)});opacity:${Opacity}`) : '';
    return `${Ring}<svg style="position:absolute;left:${X - 1}px;top:${Y - 1}px;opacity:${Opacity};transform-origin:0 0;transform:scale(${1 - 0.12 * Press});filter:drop-shadow(0 2px 3px rgba(0,0,0,.5))" width="22" height="32" viewBox="0 0 22 32"><path d="M1.500 1.500v23l5.600-5.200 3.800 8.900 4.300-1.800-3.800-8.800h7.600z" fill="#fff" stroke="#111" stroke-width="1.400" stroke-linejoin="round"/></svg>`;
}
const Tap = (T, At) => Clamp(1 - Math.abs(T - At) / 0.16);

function Caption(W, H, T, Steps) {
    return Steps.map(([Start, End, Title, Text]) => {
        const Show = Pulse(T, Start, End, 0.3);
        return Show > 0 ? `<div class="note" style="left:${W / 2}px;bottom:${H}px;opacity:${Show};transform:translate(-50%,${(1 - Show) * 8}px)"><strong>${Title}</strong>${Text ? `<span>${Text}</span>` : ''}</div>` : '';
    }).join('');
}
