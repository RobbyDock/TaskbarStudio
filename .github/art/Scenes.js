const Coral = '#f38064', Blue = '#2f8cff', Red = '#e8364f', Gold = '#f38064';
const FirstApps = ['Files', 'Edge', 'Store', 'Outlook', 'Terminal'], SecondApps = ['Files', 'Photos', 'Notepad', 'Settings', 'Xbox'], Tools = ['Calculator', 'Paint', 'Camera', 'Snipping Tool'];

// Turns a list of [time, edge] moves into how far each taskbar is in place.
function Edges(T, Moves) {
    const Shown = {};
    Moves.forEach(([Start, Edge], N) => {
        const In = N ? Ramp(T, Start + 0.22, 0.5, Out) : 1, Next = Moves[N + 1];
        const Away = Next ? Ramp(T, Next[0], 0.32) : 0;
        Shown[Edge] = Math.max(Shown[Edge] || 0, In * (1 - Away));
    });
    return Shown;
}
const Bars = (W, H, Shown, O) => Object.entries(Shown).map(([Edge, Show]) => Bar(W, H, Edge, Show, O)).join('');
const Screen = (X, Y, W, H, Content, Style = '') => Box(X, Y, W, H, `overflow:hidden;background:#000;${Style}`, Content);
const Icons = (Names, Open = [], Active = '') => Names.map(Name => ({ Html: AppIcon(Name, 24), Open: Open.includes(Name), Active: Name === Active }));
const MainMenu = Edge => [['E9D9', 'Task Manager'], null, ['E710', 'New', true], [{ left: 'E90C', right: 'E90D' }[Edge] || 'E90E', 'Taskbar position', true], ['E713', 'Taskbar settings']];

const Scenes = {
    Hero: { W: 1280, H: 640, Length: 17.4, Draw(T) {
        const Look = [[0, 'Bloom'], [1.2, 'Ember'], [4.6, 'Violet'], [8.2, 'Day'], [10.6, 'Aurora'], [13.0, 'Flow'], [15.6, 'Bloom']];
        const Zoom = 1.15, W = 638 / Zoom, H = 640 / Zoom;
        const Folder = Pulse(T, 2.3, 4.3, 0.3), Card = Pulse(T, 2.7, 6.4, 0.3), Hover = Pulse(T, 4.8, 7.6, 0.25), Quick = Pulse(T, 6.8, 10.0, 0.3), Shelf = Ramp(T, 8.0, 0.3) * (1 - Ramp(T, 15.2, 0.3)), Shown = Pulse(T, 8.4, 10.1, 0.25);
        const Tint = Pulse(T, 10.6, 13.0), Timer = Pulse(T, 13.1, 15.4), Next = Ramp(T, 4.5, 0.25), Music = Ramp(T, 1.9, 0.3) * (1 - Ramp(T, 10.2, 0.3));
        const Level = 1 - Clamp((T - 13.5) / 1.9), Second = Math.floor(T * 1.5);
        const Strip = [['CPU', `${18 + Second * 7 % 23}%`], ['RAM', `${46 + Second % 3}%`]];
        return [0, 1].map(N => {
            const Bar = Edges(T, N ? [[0, 'bottom'], [1.35, 'right'], [15.75, 'bottom']] : [[0, 'bottom'], [1.2, 'left'], [15.6, 'bottom']]);
            const Items = N ? Icons(SecondApps.slice(0, 4), ['Photos'], 'Photos') : Icons(FirstApps.slice(0, 4), ['Edge'], 'Edge');
            if (!N) Items.splice(2, 0, { Html: FolderTile(Tools, 32, Math.max(Folder, Hover)), Open: true });
            const Picture = `<img src="Calculator.png" style="width:150px;display:block">`;
            const Extra = N ? Slider('right', W, H, [W - 60 - 336, 316, 336, 156], Card, MediaCard(Next, 60 + T)) + Slider('right', W, H, [W - 60 - 360, H - 312, 360, 300], Quick, QuickSettings(Mix(40, 68, Ramp(T, 7.6, 1.0))))
                : FolderPanel(60, 72, 'Tools', Tools, { Show: Folder, Open: 'Calculator' }) + Preview(60, 58, 150, 249, 'Calculator', 'Calculator', Picture, Hover) + Preview(60, 196, 240, 150, 'Photos', 'Holiday photos', PhotoWindow(240, 150, 'Holiday photos', 'Ember'), Shown);
            const Content = WallShow(T, Look) + Bars(W, H, Bar, { Items, Tint: N ? Red : Blue, TintLevel: Tint, Strip: Tint > 0 ? Strip : null, StripFade: Tint, Media: N && Music > 0 ? { Show: Music, Next } : null, Shelf: !N && Shelf > 0 ? [{ Html: AppIcon('Photos', 24), Show: Shelf, Hover: Shown }] : null, SignsHover: N ? Quick : 0,
                LightLevel: Timer > 0 ? Level : null, LightFade: Timer, LightColor: Gold, LightPower: 0.9 }) + Extra;
            return Screen(N * 642, 0, 638, 640, Box(0, 0, W, H, `transform:scale(${Zoom});transform-origin:0 0`, Content));
        }).join('');
    } },

    Move: { W: 960, H: 540, Length: 12.6, Draw(T) {
        const W = 478, H = 540, Right = 482;
        const Moves = [[[0, 'bottom'], [2.9, 'left'], [10.0, 'bottom']], [[0, 'bottom'], [6.7, 'right'], [8.9, 'top'], [11.0, 'bottom']]];
        const Parts = Moves.map((List, N) => WallShow(T, [[0, 'Bloom']]) + Bars(W, H, Edges(T, List), { Items: N ? Icons(SecondApps.slice(0, 4), ['Photos'], 'Photos') : Icons(FirstApps.slice(0, 4), ['Edge'], 'Edge') }));
        const Drop = Pulse(T, 2.25, 2.85, 0.15), Preview = Box(0, 0, 48, H, `background:${Coral};opacity:${0.59 * Drop}`);
        const MenuShow = Pulse(T, 4.75, 6.6, 0.18), SubShow = Pulse(T, 5.45, 6.6, 0.18);
        const Flyouts = Menu(Right + 238, 326, 212, MainMenu('bottom'), { Show: MenuShow, Hot: 'Taskbar position', Heat: SubShow })
            + Menu(Right + 90, 318, 150, [['', 'Left'], ['', 'Top'], ['', 'Right'], ['E73E', 'Bottom']], { Show: SubShow, Hot: 'Right', Heat: Ramp(T, 6.0, 0.15) });

        // The app window is a picture, so the chosen edges are painted over it.
        const Card = Pulse(T, 7.4, 11.8), S = 0.72, AW = 820 * S, AH = 394 * S, MX = (960 - AW) / 2, MY = 118;
        const Now = [T < 10 ? 'left' : 'bottom', T < 8.7 ? 'right' : T < 10.8 ? 'top' : 'bottom'];
        const Spots = { left: [137, 152, 20, 144], right: [383, 152, 20, 144], top: [160, 152, 220, 20], bottom: [160, 276, 220, 20] };
        const Paint = [0, 1].map(N => Object.entries(Spots).map(([Edge, [X, Y, A, B]]) => {
            const Used = Now[N] === Edge, Dots = Used ? `<span style="display:flex;gap:5px;flex-direction:${A < B ? 'column' : 'row'}">${'<i style="width:6px;height:6px;border-radius:1px;background:#141414"></i>'.repeat(4)}</span>` : '';
            return Box(X + N * 280, Y, A, B, `border-radius:4px;display:grid;place-items:center;background:${Used ? Coral : '#2e2e2e'};border:1px solid ${Used ? Coral : '#5c5c5c'}`, Dots);
        }).join('')).join('');
        const App = Card > 0 ? `<div class="window" style="left:${MX}px;top:${MY}px;width:${AW}px;height:${AH}px;opacity:${Card};transform:scale(${Mix(0.95, 1, Card)})"><div style="position:absolute;width:820px;transform:scale(${S});transform-origin:0 0"><img src="App.png">${Paint}</div></div>` : '';
        const At = (N, Edge) => { const [X, Y, A, B] = Spots[Edge]; return [MX + (X + N * 280 + A / 2) * S, MY + (Y + B / 2) * S]; };
        const [X, Y] = Follow(T, [[0.3, [230, 330]], [1.0, [330, 517]], [1.35, [330, 517]], [2.5, [22, 270]], [3.2, [22, 270]], [4.5, [Right + 290, 517]], [4.9, [Right + 290, 517]], [5.4, [Right + 320, 422]], [5.65, [Right + 320, 422]], [6.05, [Right + 160, 408]], [6.7, [Right + 160, 408]], [8.3, At(1, 'top')], [8.9, At(1, 'top')], [9.65, At(0, 'bottom')], [10.1, At(0, 'bottom')], [10.7, At(1, 'bottom')], [11.2, At(1, 'bottom')], [12.4, [230, 330]]]);
        const Press = Math.max(Pulse(T, 1.15, 2.85, 0.15), Tap(T, 4.7), Tap(T, 6.55), Tap(T, 8.75), Tap(T, 9.9), Tap(T, 10.85));
        return Screen(0, 0, W, H, Parts[0] + Preview) + Screen(Right, 0, W, H, Parts[1]) + Flyouts + App + Cursor(X, Y, Press);
    } },

    Folders: { W: 960, H: 540, Length: 20.6, Draw(T) {
        const W = 960, H = 540, All = ['Calculator', 'Camera', 'Paint', 'Snipping Tool'], Taps = [4.3, 4.95, 5.6, 6.25];
        const Inside = All.filter((_, N) => T >= Taps[N]);
        const Made = Ramp(T, 3.2, 0.3), Dragged = T >= 8.45 && T < 9.9, Placed = T >= 9.9, Gone = Ramp(T, 19.9, 0.4), Live = Pulse(T, 16.7, 19.0, 0.22);
        const Running = Ramp(T, 14.35, 0.3, Out) * (1 - Ramp(T, 19.6, 0.3));
        const Gap = Ramp(T, 9.1, 0.3), PanelShow = Pulse(T, 11.0, 14.15, 0.28);
        const Items = Icons(['Files', 'Edge', 'Store', 'Outlook', 'Terminal', 'Settings'], ['Edge'], T > 14.4 && T < 19.7 ? '' : 'Edge');
        const Tile = Hover => FolderTile(Inside, 32, Hover);
        Items.splice(2, 0, Placed ? { Html: Tile(Math.max(PanelShow, Live)), Grow: 1 - Gone, Opacity: 1 - Gone, Open: Running > 0.5, Active: true } : { Html: '', Grow: Gap });
        if (!Placed && Made > 0) Items.push({ Html: Dragged ? '' : Tile(Pulse(T, 7.1, 8.4)), Grow: Made, Opacity: Made });
        const MenuShow = Pulse(T, 1.35, 3.1, 0.18), SubShow = Pulse(T, 2.05, 3.1, 0.18);
        const Flyouts = Menu(62, 372, 212, MainMenu('left'), { Show: MenuShow, Hot: 'New', Heat: SubShow })
            + Menu(272, 416, 184, [['F0E2', 'Taskbar folder'], ['E8A7', 'Shortcut']], { Show: SubShow, Hot: 'Taskbar folder', Heat: Ramp(T, 2.5, 0.15) });
        const Rows = ['Calculator', 'Camera', 'Notepad', 'Paint', 'Photos', 'Snipping Tool', 'Terminal', 'Word'];
        const Checks = Object.fromEntries(All.map((Name, N) => [Name, Ramp(T, Taps[N], 0.18, Out)]));
        const RowAt = Name => [180, 50 + 58 + Rows.indexOf(Name) * 40 + 19];
        const Move = Time => Follow(Time, [[0.3, [420, 300]], [1.1, [26, 430]], [1.5, [26, 430]], [1.95, [150, 432]], [2.15, [150, 432]], [2.55, [330, 437]], [3.15, [330, 437]], [3.95, RowAt(All[0])], [4.35, RowAt(All[0])], [4.75, RowAt(All[1])], [5.0, RowAt(All[1])], [5.4, RowAt(All[2])], [5.65, RowAt(All[2])], [6.05, RowAt(All[3])], [6.35, RowAt(All[3])], [6.8, [90, 78]], [7.15, [90, 78]], [8.1, [25, SlotAt(8)]], [8.4, [25, SlotAt(8)]], [9.4, [25, SlotAt(4) + 2]], [9.95, [25, SlotAt(4) + 2]], [10.4, [120, 230]], [10.8, [25, SlotAt(4) + 2]], [11.2, [25, SlotAt(4) + 2]], [11.9, [102, 114]], [12.4, [102, 114]], [13.4, [122, 176]], [14.1, [122, 176]], [14.9, [300, 300]], [15.4, [300, 300]], [16.3, [25, SlotAt(4) + 2]], [17.1, [25, SlotAt(4) + 2]], [17.7, [150, 260]], [18.9, [150, 260]], [20.2, [420, 300]]]);
        const [X, Y] = Move(T);
        const Hot = T > 3.6 && T < 6.7 ? Rows.find(Name => Math.abs(Y - RowAt(Name)[1]) < 20) : '';
        const Typed = 'Tools'.slice(0, Math.floor(Clamp((T - 12.5) / 0.11, 0, 5)));
        const Name = T < 12.35 ? 'Folder' : T < 13.4 ? `<span style="display:inline-block;min-width:130px;margin:-5px 0 0 -8px;padding:4px 7px;border:1px solid ${Coral};border-radius:4px;background:#1f1f22">${Typed || '&nbsp;'}${T % 0.8 < 0.5 ? '|' : ''}</span>` : 'Tools';
        const Press = Math.max(Tap(T, 1.3), Tap(T, 3.0), ...Taps.map(Time => Tap(T, Time)), Tap(T, 7.05), Pulse(T, 8.3, 9.9, 0.12), Tap(T, 11.0), Tap(T, 12.3), Tap(T, 14.0));
        const Held = Dragged ? Box(X - 16, Y - 16, 32, 32, 'filter:drop-shadow(0 6px 10px rgba(0,0,0,.6));opacity:.95', Tile(1)) : '';
        return Screen(0, 0, W, H, WallShow(T, [[0, 'Bloom']]) + Window('Calculator.png', 470, 40, 262, 434, Running, 1) + Bars(W, H, { left: 1 }, { Items }))
            + Flyouts + Picker(62, 50, Rows, { Show: Pulse(T, 3.2, 7.1, 0.22), Checks, Hot })
            + FolderPanel(62, 88, 'Folder', All, { Show: Pulse(T, 7.15, 8.2, 0.28), Hint: true })
            + FolderPanel(62, 88, Name, All, { Show: PanelShow, Hot: 'Calculator', Heat: Ramp(T, 13.3, 0.15) }) + Preview(60, 128, 160, 265, 'Calculator', 'Calculator', '<img src="Calculator.png" style="width:160px;display:block">', Live, Ramp(T, 17.4, 0.15)) + Held + Cursor(X, Y, Press)
            + Caption(960, 18, T, [[14.5, 16.4, 'Open apps', 'stay in their folder'], [16.8, 19.1, 'Live previews', 'when you point at it']]);
    } },

    Look: { W: 960, H: 540, Length: 16.4, Draw(Now) {
        // The edge light takes a little longer, to show its options.
        const Extra = Clamp(Now - 6.3, 0, 2.4), T = Now - Extra, W = 478, H = 540, Right = 482;
        const Own = Ramp(Extra, 0.1, 0.5), Power = Mix(0.35, 1, Ramp(Extra, 0.9, 0.8)), Shade = `rgb(${[243, 128, 100].map((V, N) => Math.round(Mix(V, [70, 225, 175][N], Own))).join(',')})`;
        const Look = [[0, 'Aurora'], [3.4, 'Blue'], [7.0, 'Violet'], [10.3, 'Ember'], [13.3, 'Aurora']];
        const Tint = Pulse(T, 0.5, 3.3), Light = Pulse(T, 3.7, 6.8), Strip = Pulse(T, 7.1, 10.1), Timer = Pulse(T, 10.4, 13.4);
        const Second = Math.floor(T), Active = T > 4.75 && T < 6.0 ? 1 : 0, Level = 1 - Clamp((T - 10.9) / 2.5);
        const Load = [23, 31, 18, 42, 27][Second % 5], Down = ['1.2 M', '3.8 M', '640 K', '2.1 M'][Second % 4], Up = ['85 K', '120 K', '64 K'][Second % 3];
        const One = N => {
            const On = Light > 0 ? (Active === N ? Ramp(T, N ? 4.75 : T < 5 ? 3.7 : 6.0, 0.2) : 0) * Light : 0;
            const Picture = N ? Drawn(28, 50, 356, 380, 1, Essay(356, 380)) : Window('Calculator.png', 116, 34, 262, 434, 1, 1);
            return WallShow(T, Look) + Picture + Bars(W, H, N ? { right: 1 } : { left: 1 }, { Items: N ? Icons([...SecondApps.slice(0, 4), 'Word'], ['Word'], Active ? 'Word' : '') : Icons([...FirstApps.slice(0, 4), 'Calculator'], ['Calculator'], Active ? '' : 'Calculator'), Tint: N ? Red : Blue, TintLevel: Tint,
                Strip: Strip > 0 ? [['CPU', Load + '%'], ['RAM', (47 + Second % 2) + '%'], ['Down', Down], ['Up', Up]] : null, StripFade: Strip,
                LightLevel: Timer > 0 ? Level : On > 0 ? 1 : null, LightFade: Timer > 0 ? Timer : On, LightColor: Timer > 0 ? Gold : Shade, LightPower: Timer > 0 ? 0.9 : Power, Signs: ['E767'] });
        };
        const [X, Y] = Follow(T, [[3.5, [250, 72]], [4.0, [250, 72]], [4.65, [680, 74]], [5.3, [680, 74]], [5.9, [250, 72]]]);
        return Screen(0, 0, W, H, One(0)) + Screen(Right, 0, W, H, One(1)) + Cursor(X, Y, Math.max(Tap(T, 4.75), Tap(T, 6.0)), Pulse(T, 3.6, 6.8))
            + Caption(960, 18, Now, [[3.7, 6.3, 'Edge light', 'shows where you are working'], [6.5, 9.1, 'Edge light', 'in your color, as bright as you like']])
            + Caption(960, 18, T, [[0.5, 3.2, 'Tint', 'a color for each display'], [7.1, 10.0, 'Status strip', 'live numbers in the empty space'], [10.4, 13.3, 'Focus timer', 'time runs out along the edge']]);
    } },

    Shortcuts: { W: 960, H: 540, Length: 13.2, Draw(T) {
        const W = 960, H = 540, Desktop = Ramp(T, 11.9, 0.3), Starts = [2.75, 3.35], Typed = 0.35 + 0.65 * Clamp((T - 3.7) / 7);
        const Show = Starts.map(Start => Ramp(T, Start, 0.3, Out) * (1 - Desktop));
        const Windows = Drawn(60, 68, 410, 404, Show[0], Article(410, 404)) + Drawn(490, 68, 410, 404, Show[1], Essay(410, 404, Typed));
        const Flyout = Menu(610, 254, 212, [['E9D9', 'Task Manager'], null, ['E7BE', 'Homework'], null, ...MainMenu('bottom').slice(2)], { Show: Pulse(T, 1.25, 2.6, 0.18), Hot: 'Homework', Heat: Ramp(T, 1.85, 0.15) });
        const Volume = Math.round(Follow(T, [[5.6, 30], [7.0, 64]]) / 2) * 2, Sound = Pulse(T, 5.6, 7.7, 0.2);
        const Meter = VolumeMeter(W / 2 - 118, 412, 'Speakers', Volume, Sound);
        const Timer = Pulse(T, 8.45, 11.1), Level = 1 - Clamp((T - 8.8) / 2.2);
        const [X, Y] = Follow(T, [[0.3, [420, 300]], [1.05, [640, 517]], [1.4, [640, 517]], [1.9, [700, 312]], [2.6, [700, 312]], [5.2, [640, 517]], [12.2, [640, 517]], [13.0, [420, 300]]]);
        const Wheel = Pulse(T, 5.5, 7.1, 0.2), Middle = Pulse(T, 8.1, 8.7, 0.15), Twice = Pulse(T, 11.4, 12.1, 0.15), Mouse = Math.max(Wheel, Middle, Twice);
        // A small mouse shows which button is used.
        const Hint = Mouse > 0 ? `<svg style="position:absolute;left:${X + 24}px;top:${Y - 50}px;opacity:${Mouse}" width="30" height="42" viewBox="0 0 30 42"><rect x="1.500" y="1.500" width="27" height="39" rx="13.500" fill="#17151d" stroke="#fff" stroke-width="2"/>${Twice > 0 ? `<path d="M15 2.500A12.500 12.500 0 0 0 2.500 15v4H15z" fill="${Coral}" opacity="${Math.max(Tap(T, 11.65), Tap(T, 11.85), 0.25)}"/>` : ''}<rect x="12.500" y="${8 + (Wheel > 0 ? 4 - T * 14 % 5 : 0)}" width="5" height="9" rx="2.500" fill="${Middle > 0 || Wheel > 0 ? Coral : '#fff'}"/></svg>` : '';
        return Screen(0, 0, W, H, WallShow(T, [[0, 'Violet']]) + Windows + Bars(W, H, { bottom: 1 }, { Items: [...Icons(['Files', 'Edge', 'Store', 'Outlook'], T > Starts[0] ? ['Edge'] : []), { Html: SymbolTile('E7BE', 24) }, ...(T > Starts[1] ? Icons(['Word'], ['Word'], 'Word') : [])], LightLevel: Timer > 0 ? Level : null, LightFade: Timer, LightColor: Gold, LightPower: 0.9 }))
            + Flyout + Meter + Cursor(X, Y, Math.max(Tap(T, 1.2), Tap(T, 2.45), Tap(T, 8.4), Tap(T, 11.65), Tap(T, 11.85))) + Hint
            + Caption(960, 482, T, [[0.5, 4.9, 'Your own shortcuts', 'one click opens several things'], [5.3, 7.7, 'Scroll', 'to change the volume'], [8.0, 10.9, 'Middle-click', 'to start a focus timer'], [11.2, 12.8, 'Double-click', 'to show the desktop']]);
    } },

    Media: { W: 960, H: 540, Length: 16.4, Draw(T) {
        const W = 478, H = 540, Right = 482;
        const Card = Pulse(T, 1.5, 5.0, 0.28), Next = Ramp(T, 3.45, 0.25) * (1 - Ramp(T, 15.6, 0.4)), Time = T < 3.45 ? 101 + T : T - 3.45, Quick = Pulse(T, 12.0, 14.9, 0.3);
        const First = Follow(T, [[6.5, 30], [7.9, 64]]), Second = Follow(T, [[9.2, 58], [10.5, 26]]);
        const One = WallShow(T, [[0, 'Violet']]) + Bars(W, H, { left: 1 }, { Items: Icons(FirstApps.slice(0, 4), ['Edge'], 'Edge'), Media: { Next, Hover: Card } })
            + Slider('left', W, H, [60, 226, 336, 156], Card, MediaCard(Next, Time, { Hot: Pulse(T, 3.0, 3.9, 0.15) })) + VolumeMeter(60, 330, 'Desk speakers', First, Pulse(T, 6.4, 8.7, 0.2));
        const Two = WallShow(T, [[0, 'Violet']]) + Bars(W, H, { bottom: 1 }, { Items: [], Media: { Next }, SignsHover: Pulse(T, 8.9, 15.0) })
            + VolumeMeter(121, 404, 'Living room TV', Second, Pulse(T, 9.1, 11.3, 0.2)) + Slider('bottom', W, H, [106, 180, 360, 300], Quick, QuickSettings(Second));
        const [X, Y] = Follow(T, [[0.3, [250, 200]], [1.2, [25, 318]], [1.7, [25, 318]], [2.7, [270, 312]], [3.7, [270, 312]], [4.7, [250, 130]], [5.1, [250, 130]], [6.1, [25, 262]], [8.3, [25, 262]], [9.0, [Right + 372, 517]], [11.6, [Right + 372, 517]], [12.6, [Right + 372, 517]], [13.6, [Right + 390, 330]], [14.6, [Right + 390, 330]], [15.9, [250, 200]]]);
        const Wheel = Pulse(T, 6.3, 8.1, 0.2) + Pulse(T, 9.1, 10.7, 0.2);
        const Hint = Wheel > 0 ? `<svg style="position:absolute;left:${X + 24}px;top:${Y - 50}px;opacity:${Wheel}" width="30" height="42" viewBox="0 0 30 42"><rect x="1.500" y="1.500" width="27" height="39" rx="13.500" fill="#17151d" stroke="#fff" stroke-width="2"/><rect x="12.500" y="${8 + (T > 9 ? T * 14 % 5 : 4 - T * 14 % 5)}" width="5" height="9" rx="2.500" fill="${Coral}"/></svg>` : '';
        return Screen(0, 0, W, H, One) + Screen(Right, 0, W, H, Two) + Cursor(X, Y, Math.max(Tap(T, 1.45), Tap(T, 3.4), Tap(T, 4.95), Tap(T, 11.95), Tap(T, 14.8))) + Hint
            + Caption(960, 482, T, [[0.6, 5.2, 'Media controls', 'on any taskbar'], [6.0, 11.0, 'Volume', 'each display has its own speakers'], [11.5, 15.2, 'Tray', 'opens beside the clock you use']]);
    } },

    Shelf: { W: 960, H: 540, Length: 13.8, Draw(T) {
        const W = 478, H = 540, Right = 482, Y0 = SlotAt(6) + 9;
        // The first window goes to the left taskbar and the second one to the right.
        const PW = 300, PH = 200, One = Follow(T, [[1.2, [110, 90]], [2.5, [14, Y0 - 14]], [2.7, [14, Y0 - 14]]]), Two = Follow(T, [[4.6, [Right + 52, 110]], [5.9, [Right + 300, Y0 - 14]], [6.1, [Right + 300, Y0 - 14]]]);
        const PutOne = Ramp(T, 2.75, 0.3), PutTwo = Ramp(T, 6.15, 0.3), Back = Ramp(T, 9.85, 0.35, Out), BackTwo = Ramp(T, 12.6, 0.4);
        const Slot = Pulse(T, 2.1, 2.8, 0.15), SlotTwo = Pulse(T, 5.5, 6.2, 0.15), Live = Pulse(T, 7.9, 9.8, 0.22);
        const Parked = PutOne * (1 - Back), ParkedTwo = PutTwo * (1 - BackTwo);
        const Shelf = (Show, Slot, Icon, Hover) => Show > 0 || Slot > 0 ? [{ Html: Show > 0.5 ? AppIcon(Icon, 24) : '', Show: Math.max(Show, Slot), Slot, Hover }] : null;
        const Items = (Names, Used) => Icons(Names, Used, Used[0]);
        const Photo = PhotoWindow(PW, PH, 'Holiday photos', 'Ember');
        const Fly = (Left, Top, Size, Gone, Content, BoxW, BoxH, Origin) => Gone < 1 ? Box(Left, Top, BoxW, BoxH, `border-radius:8px;overflow:hidden;box-shadow:0 0 0 1px rgba(255,255,255,.12),0 18px 44px rgba(0,0,0,.5);opacity:${1 - Gone};transform-origin:${Origin};transform:scale(${Mix(Size, 0.1, Gone)})`, Content) : '';
        const Bar1 = WallShow(T, [[0, 'Day']]) + Bars(W, H, { left: 1 }, { Items: Items(FirstApps.slice(0, 4), ['Edge']), Shelf: Shelf(Parked, Slot, 'Photos', Live) });
        const Bar2 = WallShow(T, [[0, 'Day']]) + Bars(W, H, { right: 1 }, { Items: Items(SecondApps.slice(0, 4), []), Shelf: Shelf(ParkedTwo, SlotTwo, 'Word', 0) });
        const Windows = (PutOne < 1 ? Fly(...One, 1, PutOne, Photo, PW, PH, '10px 14px') : '') + (Back > 0 ? Fly(110, 90, 1, 1 - Back, Photo, PW, PH, '-90px 200px') : '')
            + (PutTwo < 1 ? Fly(...Two, 1, PutTwo, Essay(320, 288), 320, 288, '140px 14px') : '') + (BackTwo > 0 ? Fly(Right + 52, 110, 1, 1 - BackTwo, Essay(320, 288), 320, 288, '400px 200px') : '');
        const Grab = [One[0] + 12, One[1] + 14], GrabTwo = [Two[0] + 140, Two[1] + 14], Icon = [26, Y0 + 2];
        const Path = Follow(T, [[0.3, [260, 330]], [1.0, [122, 104]], [2.9, [26, Y0]], [3.3, [26, Y0]], [4.3, [Right + 192, 124]], [6.3, [Right + 440, Y0]], [7.2, Icon], [10.2, Icon], [11.2, [260, 330]], [13.4, [260, 330]]]);
        const [X, Y] = T >= 1.0 && T <= 2.75 ? Grab : T >= 4.3 && T <= 6.15 ? GrabTwo : Path;
        return Screen(0, 0, W, H, Bar1) + Screen(Right, 0, W, H, Bar2) + Windows + Preview(60, 190, 240, 160, 'Photos', 'Holiday photos', PhotoWindow(240, 160, 'Holiday photos', 'Ember'), Live)
            + Cursor(X, Y, Math.max(Pulse(T, 1.05, 2.75, 0.12), Pulse(T, 4.4, 6.15, 0.12), Tap(T, 9.75)))
            + Caption(960, 18, T, [[0.7, 3.4, 'Window shelf', 'drag a window to a taskbar to put it away'], [4.2, 6.9, 'Every taskbar', 'has its own shelf'], [7.6, 9.7, 'Point at it', 'to see it'], [9.9, 12.2, 'Click', 'to bring it back']]);
    } },

    Hide: { W: 420, H: 260, Length: 5.6, Draw(T) {
        const [X, Y] = Follow(T, [[0.4, [260, 150]], [1.2, [3, 120]], [1.7, [3, 120]], [2.3, [24, 148]], [2.9, [24, 148]], [3.6, [260, 150]]]);
        return Screen(0, 0, 420, 260, WallShow(T, [[0, 'Ember']]) + Bars(420, 260, { left: Pulse(T, 1.3, 3.5, 0.35) }, { Items: Icons(['Files', 'Edge', 'Store'], ['Edge'], 'Edge'), NoTray: true })) + Cursor(X, Y);
    } },

    Theme: { W: 420, H: 260, Length: 5.6, Draw(T) {
        const Day = Pulse(T, 1.6, 4.3, 0.5), Edge = Mix(-15, 115, Day);
        const Half = Light => WallShow(T, [[0, 'Bloom']]) + Bars(420, 260, { bottom: 1 }, { Items: Icons(['Files', 'Edge', 'Store'], ['Edge'], 'Edge'), Light });
        return Screen(0, 0, 420, 260, Half(false)) + Screen(0, 0, 420, 260, Half(true), `clip-path:polygon(0 0,${Edge + 12}% 0,${Edge - 12}% 100%,0 100%)`);
    } },

    Desktop: { W: 420, H: 260, Length: 5.6, Draw(T) {
        const Here = 1 - Pulse(T, 1.6, 3.9, 0.3), Line = Pulse(T, 1.15, 4.4, 0.2);
        const [X, Y] = Follow(T, [[0.4, [190, 130]], [1.3, [396, 241]], [4.2, [396, 241]], [5.1, [190, 130]]]);
        return Screen(0, 0, 420, 260, WallShow(T, [[0, 'Aurora']]) + Window('Calculator.png', 24, 14, 140, 232, Here, 1) + Drawn(126, 34, 228, 204, Here, Essay(228, 204))
            + Bars(420, 260, { right: 1 }, { Items: Icons(['Files', 'Calculator', 'Word'], ['Calculator', 'Word']), NoTray: true }) + Box(380, 254, 32, 1, `background:#fff;opacity:${0.7 * Line}`)) + Cursor(X, Y, Math.max(Tap(T, 1.55), Tap(T, 3.85)));
    } },
};
