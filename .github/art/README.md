# Animation sources

These files draw the animations in the README.

- `Kit.js` has the shared parts, such as taskbars, menus and folders.
- `Scenes.js` has one function of time per animation.
- `Render.mjs` draws the frames with headless Chromium, and `Pack.py` joins them into a WebP file.

The pictures are not included, because they belong to Microsoft:

- `icons` holds 96 px app icons, named after the app.
- `walls` holds `Aurora`, `Bloom`, `Blue`, `Day`, `Ember`, `Flow` and `Violet`, which are wallpapers from `C:\Windows\Web\Wallpaper`.
- `Calculator.png` is a picture of that window. `App.png` is the top of the settings window, 820 by 394 px.

```
node Render.mjs <browser.exe> <frame folder> 1.3333333 25 Folders
python Pack.py <frame folder>\Folders demo-folders.webp 25 78
```

`Hero` uses scale 1. The small cards use scale 1.5.
