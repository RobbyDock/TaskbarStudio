// Draws the scenes to PNG frames with headless Chromium.
// Use: node Render.mjs <browser.exe> <output folder> <scale> <frames per second> <scene> [time ...]
import { spawn } from 'node:child_process';
import { mkdirSync, writeFileSync, rmSync } from 'node:fs';
import { pathToFileURL, fileURLToPath } from 'node:url';
import path from 'node:path';

const [Browser, Folder, Scale, Rate, Scene, ...Times] = process.argv.slice(2);
const Here = path.dirname(fileURLToPath(import.meta.url));
const Out = path.join(Folder, Scene), Profile = path.join(Folder, 'Profile-' + Scene);
rmSync(Out, { recursive: true, force: true });
mkdirSync(Out, { recursive: true });
const App = spawn(Browser, ['--remote-debugging-port=0', `--user-data-dir=${Profile}`, '--allow-file-access-from-files', 'about:blank'], { stdio: ['ignore', 'ignore', 'pipe'] });
const Address = await new Promise(Done => { let Text = ''; App.stderr.on('data', Part => { Text += Part; const Match = Text.match(/ws:\/\/\S+/); if (Match) Done(Match[0]); }); });
const Port = new URL(Address).port;
const Tab = (await (await fetch(`http://127.0.0.1:${Port}/json`)).json()).find(Item => Item.type === 'page');
const Link = new WebSocket(Tab.webSocketDebuggerUrl);
await new Promise(Done => Link.onopen = Done);
let Next = 0; const Waiting = new Map();
Link.onmessage = ({ data }) => { const Reply = JSON.parse(data); Waiting.get(Reply.id)?.(Reply); Waiting.delete(Reply.id); };
const Send = (method, params = {}) => new Promise(Done => { Waiting.set(++Next, Done); Link.send(JSON.stringify({ id: Next, method, params })); });
const Run = async Code => { const { result } = await Send('Runtime.evaluate', { expression: Code, returnByValue: true, awaitPromise: true }); if (result.exceptionDetails) throw new Error(result.exceptionDetails.exception?.description); return result.result.value; };
await Send('Page.navigate', { url: pathToFileURL(path.join(Here, 'Page.html')).href });
await new Promise(Done => setTimeout(Done, 800));
const { W, H, Length } = await Run(`({ W: Scenes.${Scene}.W, H: Scenes.${Scene}.H, Length: Scenes.${Scene}.Length })`);
await Send('Emulation.setDeviceMetricsOverride', { width: W, height: H, deviceScaleFactor: Number(Scale), mobile: false });
const List = Times.length ? Times.map(Number) : Array.from({ length: Math.round(Length * Rate) }, (_, N) => N / Rate);
for (const [N, T] of List.entries()) {
    await Run(`Draw('${Scene}', ${T}).then(() => document.fonts.ready).then(() => 1)`);
    const { result } = await Send('Page.captureScreenshot', { format: 'png' });
    writeFileSync(path.join(Out, String(N).padStart(4, '0') + '.png'), Buffer.from(result.data, 'base64'));
}
console.log(Scene, List.length, 'frames');
Link.close(); App.kill();
