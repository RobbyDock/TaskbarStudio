<div align="center">

<p><img src=".github/assets/hero.webp" alt="Two displays, each with its own taskbar on its own side, with a folder, live previews, media controls, quick settings, a tint and a focus timer" width="100%"></p>

<h1>Taskbar Studio</h1>

<p>A taskbar for every display, on the side you want.</p>

<a href="https://github.com/RobbyDock/TaskbarStudio/releases/latest"><img src=".github/assets/button-download.svg" alt="Download the latest version" height="52"></a> <a href="#-which-windows"><img src=".github/assets/button-windows.svg" alt="Which Windows?" height="52"></a>

[![Latest version](https://img.shields.io/github/v/release/RobbyDock/TaskbarStudio?style=flat-square&label=version&color=e8364f)](https://github.com/RobbyDock/TaskbarStudio/releases/latest) [![CI](https://github.com/RobbyDock/TaskbarStudio/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/RobbyDock/TaskbarStudio/actions/workflows/ci.yml) ![Windows 11](https://img.shields.io/badge/runs_on-Windows_11-e8364f?style=flat-square) ![Written in C++](https://img.shields.io/badge/built_with-C%2B%2B-8c62be?style=flat-square) ![No account, no tracking](https://img.shields.io/badge/account_and_tracking-none-22b365?style=flat-square) ![MIT license](https://img.shields.io/badge/license-MIT-555?style=flat-square) ![Unofficial](https://img.shields.io/badge/unofficial-not_affiliated_with_Microsoft-555?style=flat-square)

</div>

---

Windows 11 can move the taskbar again, but it moves on every display at once.

Taskbar Studio gives each display its own, then adds the things I kept missing: folders, media controls, a place to park windows and more. It all follows the look of Windows 11.

## 🖥️ A side for each display

Left on one, right on the other, or any mix you like. Drag an empty part of the taskbar, right-click it, or click an edge in the app.

<p align="center"><img src=".github/assets/demo-move.webp" alt="Moving a taskbar by dragging it, from the right-click menu and from the app" width="100%"></p>

## 📁 Folders on the taskbar

Group apps, websites, files and folders behind one button, like on a phone. Right-click the taskbar, choose **New > Taskbar folder**, pick what goes in, then drag the button between your icons.

<p align="center"><img src=".github/assets/demo-folders.webp" alt="Making a folder, filling it, dragging it between the icons, renaming it, opening an app from it and seeing a live preview" width="100%"></p>

An app in a folder leaves the taskbar while it runs, and the folder shows that it's open. Point at the folder, or at an app inside it, to see live pictures of its windows. They work like the ones on the Windows taskbar.

You can also hold a file or an app over a folder to open it, then drop it inside. Drag items around to sort them, and right-click one to remove it.

## 🎵 Music, volume and tray on every display

See what is playing on any taskbar, pause or skip, and open a card with the cover and position. Scroll over the tray to change the volume. You choose which speakers belong to each display. The hidden icons and quick settings of Windows open beside the clock that you use, not only on the main display. Turn on **Media controls** under **Appearance** and **Tray on every taskbar** under **Multiple displays** first.

<p align="center"><img src=".github/assets/demo-media.webp" alt="Media controls with their card, a different volume for each display, and the quick settings on the second display" width="100%"></p>

## 🗄️ Park a window on the taskbar

Drag a window to a taskbar to put it away. Point at its icon to see it, and click to bring it back. Every taskbar has its own shelf. Turn on **Window shelf** under **Behavior** first.

<p align="center"><img src=".github/assets/demo-shelf.webp" alt="Dragging two windows to the shelves of two taskbars, looking at one and bringing it back" width="100%"></p>

## 💡 See more at a glance

Give each taskbar a color, light up the display you're working on, or put live numbers in the empty space. You choose the color and the intensity of the light. The focus timer runs out along the edge of every taskbar.

<p align="center"><img src=".github/assets/demo-look.webp" alt="Tint, edge light, status strip and focus timer on two displays" width="100%"></p>

## 🧰 Shortcuts and gestures

Add your own items to the taskbar's right-click menu, or put them on the taskbar with an icon of their own. One shortcut can open several things in a row. There are ready-made items too, such as muting the microphone, keeping the PC awake or swapping the windows of two displays. Middle-click, double-click and scroll on an empty part of the taskbar can each do something too.

<p align="center"><img src=".github/assets/demo-shortcuts.webp" alt="A homework shortcut that opens an essay and an article, scrolling for volume, and gestures" width="100%"></p>

## ✨ And the rest

| Hide one taskbar | Light and dark in one click | Show desktop everywhere |
|:-:|:-:|:-:|
| <img src=".github/assets/card-hide.webp" alt="A hidden taskbar slides in when the mouse touches the edge" width="270"> | <img src=".github/assets/card-theme.webp" alt="The taskbar changes between light and dark" width="270"> | <img src=".github/assets/card-desktop.webp" alt="A click in the far corner shows the desktop" width="270"> |
| On any edge, for each display | A ready-made item for the menu | The far corner works on every taskbar |

| | Also | Details |
|---|---|---|
| 🎛️ | **Settings for each display** | Icon alignment, size, search, task view, badges and more. **Taskbar settings** in the right-click menu opens them. |
| 📍 | **Start in the right place** | It opens next to the taskbar you clicked. |
| 💾 | **Backup** | Save your whole setup in one file, use it on another PC, and undo it. The file does not name your account or displays. |
| 🔒 | **Lock** | Keeps the taskbars where they are. |
| 🎨 | **Looks at home** | The window follows your Windows colors, light or dark. |

The tint, edge light, status strip, media controls, window shelf, extra trays, gestures and extra menu items are off until you turn them on.

<p align="center"><img src=".github/assets/window-folders.png" alt="The Folders page in Taskbar Studio" width="49%"> <img src=".github/assets/window-displays.png" alt="The Multiple displays page in Taskbar Studio" width="49%"></p>

## 🪟 Which Windows?

It needs the movable taskbar that Microsoft added to Windows 11 in 2026. I use 26H2, so that's the one I've tested for real.

| | Windows | Build | |
|:-:|---|---|---|
| ✅ | **Windows 11 26H2** | 26300 or later | Tested on 26300.10253 and 26340.10280 |
| 👍 | Windows 11 25H2 | 26200.9278 or later | Needs KB5120998 or a newer update |
| 👍 | Windows 11 24H2 | 26100.9278 or later | Needs KB5120998 or a newer update |
| 🧪 | Windows 11 26H1 | 28000.3079 or later | |
| ❌ | Windows 11 23H2 and older | | The taskbar can't move |
| ❌ | Windows 10 | | The taskbar works differently |
| ❌ | Windows on ARM | | |

✅ tested &nbsp; 👍 should work &nbsp; 🧪 might work &nbsp; ❌ not supported

> [!NOTE]
> Microsoft turned the movable taskbar on in stages. If **Settings > Personalization > Taskbar > Taskbar behaviors** has no position setting, install the latest updates first.

> [!TIP]
> On one of the untested versions? Please [open an issue](../../issues) and tell me how it went, even if everything worked.

## 🚀 Get started

1. **Download [TaskbarStudioSetup.exe](https://github.com/RobbyDock/TaskbarStudio/releases/latest/download/TaskbarStudioSetup.exe)** and open it. It installs for you only and needs no administrator rights.
2. **Click the edge you want** on each display in the window that opens.
3. **Right-click the taskbar** whenever you want to move it, make a folder or open the settings.

> [!NOTE]
> The app isn't signed, because certificates cost money every year. Windows may say it protected your PC. Choose **More info**, then **Run anyway**.

To update, download the new version and open it. Your settings stay. The taskbars disappear for a moment while the files change.

To remove it, go to **Settings > Apps > Installed apps**.

Startup is on by default, with a switch for it under **Behavior**.

The first start downloads about 58 MB from Microsoft to learn where things are in your version of the taskbar. The app keeps a few numbers and deletes the rest. It does this again after an update that changes the taskbar, and keeps trying when you're offline. When you add a website, the app gets its icon from that website.

<details>
<summary><b>🔨 Build it yourself</b></summary>

<br>

Install the [Visual Studio Build Tools](https://visualstudio.microsoft.com/downloads/) with the C++ workload and a Windows 11 SDK. Then run this in the project folder:

```bat
Build.cmd
```

The installer ends up in `Build\TaskbarStudioSetup.exe`. You can also run `Build\TaskbarStudio.exe` straight from there. `Test.cmd` builds and runs the tests.

</details>

<details>
<summary><b>⚙️ Settings and files</b></summary>

<br>

The installer puts the app in `%LOCALAPPDATA%\Programs\Taskbar Studio`. Your settings live in `%LOCALAPPDATA%\Taskbar Studio`. To keep them with the app instead, make a `Data` folder next to `TaskbarStudio.exe`.

The main display uses the normal Windows settings, so the Settings app and Taskbar Studio always agree about it.

</details>

<details>
<summary><b>🛠️ How it works</b></summary>

<br>

- `TaskbarStudio.exe` is the tray icon and the window. It also draws the folders and the other extras.
- `TaskbarStudioHook.dll` runs inside Explorer and gives each taskbar its own settings.
- `TaskbarStudioLoader.dll` lets Explorer load the part above when it starts, so your taskbars are right before the app runs.
- `TaskbarStudioStart.dll` runs inside Start, quick settings and the calendar, so that each one opens from the right taskbar.
- `TaskbarStudioSetup.exe` installs the app for the current user and removes it again.

If the taskbar files don't match what the app expects, it changes nothing. After each change it checks that the taskbars really moved, and tells you when they didn't.

If Explorer keeps closing, the app first keeps only the taskbar sides, and then turns itself off until the next Windows update or until you turn it on again. You can also hold **Ctrl+Shift** while Explorer starts to turn it off.

</details>

<details>
<summary><b>🛟 If the taskbar misbehaves</b></summary>

<br>

Choose **Exit** from the tray icon. Every display goes back to the Windows settings. If you can't reach the icon, end `TaskbarStudio.exe` in Task Manager and restart Windows Explorer there.

</details>

## 📝 Notes

- Search boxes and small taskbars only work at the top and bottom. That's a Windows limit.
- The Windows setting for automatic hiding only works when every taskbar is at the bottom. With **Allow different settings per display** on, the app hides each taskbar on its own, on any edge.
- New folders and the status strip stay hidden while a taskbar has no room for them.
- Choosing speakers for a display only decides which volume you change there. Windows still picks where each app plays its sound.
- A folder between your icons is a normal pinned button, so it shows on every taskbar and only you can unpin it. Its tooltip keeps the name it had when you placed it.
- Unpin your folders before you remove the app.
- On the left and right, the clock shows seconds when you point at it.
- I'm not affiliated with Microsoft.
- The code is under the [MIT license](LICENSE). It uses [MinHook](ThirdParty/MinHook/LICENSE.txt), which has its own.
