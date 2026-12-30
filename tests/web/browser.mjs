// A headless Chrome for the browser tests (tests/web/CMakeLists.txt): a server for the app's folder, the page opened in
// a browser of its own, and its DevTools protocol. Node.js alone, no packages.
import { spawn } from 'node:child_process';
import { createReadStream, existsSync, mkdtempSync, readFileSync, rmSync, statSync } from 'node:fs';
import { createServer } from 'node:http';
import { tmpdir } from 'node:os';
import { extname, join, normalize } from 'node:path';

const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.css': 'text/css',
                '.json': 'application/json', '.webmanifest': 'application/manifest+json', '.svg': 'image/svg+xml',
                '.png': 'image/png', '.jpg': 'image/jpeg', '.ico': 'image/x-icon', '.woff2': 'font/woff2',
                '.mp4': 'video/mp4' };

export const wait = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

/** The browser to test in, or null. */
export function findChrome() {
    const programs = [process.env.PROGRAMFILES, process.env['PROGRAMFILES(X86)'], process.env.LOCALAPPDATA];
    return [process.env.CHROME,
            ...programs.map((folder) => folder && join(folder, 'Google/Chrome/Application/chrome.exe')),
            '/usr/bin/google-chrome', '/usr/bin/chromium', '/usr/bin/chromium-browser',
    ].find((path) => path && existsSync(path)) ?? null;
}

/**
 * Serves the files of `folders`, the first that has one, on a port of its own. `answer(request, response)` comes first:
 * true when it answered. `headers` go with every file. Files are served in ranges, which seeking in a video needs.
 */
export async function serve(folders, { headers = {}, answer = () => false } = {}) {
    const server = createServer((request, response) => {
        const path = normalize(decodeURIComponent(new URL(request.url, 'http://x').pathname)).replace(/^[\\/]+/, '');
        if (answer(request, response)) return;
        const file = folders.map((folder) => join(folder, path || 'index.html'))
            .find((name) => existsSync(name) && statSync(name).isFile());
        if (!file) {
            response.writeHead(404, headers).end();
            return;
        }
        const { size } = statSync(file);
        const [, from, to] = /^bytes=(\d+)-(\d*)$/.exec(request.headers.range ?? '') ?? [];
        const start = Number(from ?? 0);
        const end = Math.min(to ? Number(to) : size - 1, size - 1);
        response.writeHead(from ? 206 : 200, {
            ...headers, 'Accept-Ranges': 'bytes', 'Content-Length': end - start + 1,
            'Content-Type': types[extname(file)] ?? 'application/octet-stream',
            ...(from && { 'Content-Range': `bytes ${start}-${end}/${size}` }),
        });
        createReadStream(file, { start, end }).pipe(response);
    });
    await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
    return {
        url: `http://127.0.0.1:${server.address().port}`,
        close() {
            server.closeAllConnections();
            server.close();
        },
    };
}

/**
 * Opens `url` in a new headless browser, silent and with a profile of its own, whose cameras are made up, `cameras` of
 * them: a test never turns a real one on. `before`: JavaScript that runs first in the page; `args`: more of Chrome's.
 */
export async function openPage(chrome, url, { before = '', gpu = false, cameras = 1, args = [] } = {}) {
    const profile = mkdtempSync(join(tmpdir(), 'imlui-web-test-'));
    const browser = spawn(chrome, [
        `--use-fake-device-for-media-stream=device-count=${cameras}`,
        '--headless=new', '--mute-audio', '--remote-debugging-port=0', `--user-data-dir=${profile}`,
        '--no-first-run', '--no-default-browser-check', '--disable-extensions', '--disable-background-networking',
        '--autoplay-policy=document-user-activation-required', // as on a desktop, whatever headless does by default
        ...(gpu ? [] : ['--use-angle=swiftshader', '--enable-unsafe-swiftshader']), // the same pictures on every machine
        '--window-size=800,600', ...args, 'about:blank',
    ], { stdio: 'ignore' });
    const gone = new Promise((resolve) => browser.once('exit', resolve));
    const close = async () => {
        browser.kill();
        await gone;
        // Its helper programs end a little later, and may still write there.
        for (let i = 0; i < 50 && existsSync(profile); ++i) {
            try {
                rmSync(profile, { recursive: true, force: true });
            } catch {
                await wait(200);
            }
        }
    };
    try {
        const portFile = join(profile, 'DevToolsActivePort');
        for (let i = 0; !existsSync(portFile) || !readFileSync(portFile, 'utf8').includes('\n'); ++i) {
            if (i > 200) throw new Error('Chrome didn\'t start');
            await wait(100);
        }
        const port = readFileSync(portFile, 'utf8').split('\n')[0];
        const targets = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
        const socket = new WebSocket(targets.find(({ type }) => type === 'page').webSocketDebuggerUrl);
        await new Promise((resolve, reject) => { socket.onopen = resolve; socket.onerror = reject; });
        const page = new Page(socket, close);
        await page.send('Runtime.enable');
        await page.send('Page.enable');
        await page.send('Page.addScriptToEvaluateOnNewDocument', { source: before });
        await page.send('Page.navigate', { url });
        return page;
    } catch (error) {
        await close();
        throw error;
    }
}

class Page {
    #socket;
    #calls = new Map();
    #count = 0;
    /** What the page wrote to its console, and its exceptions. */
    console = [];

    constructor(socket, close) {
        this.#socket = socket;
        this.close = close;
        socket.onmessage = ({ data }) => {
            const { id, result, error, method, params } = JSON.parse(data);
            if (id) {
                const { resolve, reject } = this.#calls.get(id);
                this.#calls.delete(id);
                if (error) reject(new Error(error.message));
                else resolve(result);
            } else if (method === 'Runtime.consoleAPICalled') {
                this.console.push(params.args.map(({ value, description }) => value ?? description).join(' '));
            } else if (method === 'Runtime.exceptionThrown') {
                const { text, exception } = params.exceptionDetails;
                this.console.push(`exception: ${exception?.description ?? text}`);
            }
        };
    }

    send(method, params = {}) {
        const id = ++this.#count;
        this.#socket.send(JSON.stringify({ id, method, params }));
        return new Promise((resolve, reject) => { this.#calls.set(id, { resolve, reject }); });
    }

    /** The value of a JavaScript expression in the page; a promise is waited for. */
    async run(expression) {
        const { result, exceptionDetails } =
            await this.send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true });
        if (exceptionDetails) throw new Error(exceptionDetails.exception?.description ?? exceptionDetails.text);
        return result.value;
    }

    /** What the app's Lua returns for `code`, a function's body, as text (lua_runner.cppm). */
    async lua(code) {
        const answer = await this.run(`(() => {
            const code = stringToNewUTF8(${JSON.stringify(code)});
            const answer = UTF8ToString(Module._imlui_test_run(code));
            _free(code);
            return answer;
        })()`);
        if (/^error: |^no answer$/.test(answer)) throw new Error(`${code}: ${answer}`);
        return answer;
    }

    /** Waits until `condition()` gives something, which it returns. */
    async until(what, condition, ms = 10000) {
        for (const end = Date.now() + ms; Date.now() < end; await wait(20)) {
            const value = await condition();
            if (value) return value;
        }
        throw new Error(`never: ${what}\n${this.console.join('\n')}`);
    }

    async click(x, y) {
        for (const type of ['mousePressed', 'mouseReleased'])
            await this.send('Input.dispatchMouseEvent', { type, x, y, button: 'left', clickCount: 1 });
    }

    /** The page as it is seen: a PNG in base64. */
    async screenshot() { return (await this.send('Page.captureScreenshot')).data; }

    /** The colors ([r, g, b]) at `points` ([x, y]) of the page as it is seen. */
    async colors(...points) {
        const picture = await this.screenshot();
        return JSON.parse(await this.run(`(async () => {
            const bytes = await (await fetch('data:image/png;base64,${picture}')).blob();
            const bitmap = await createImageBitmap(bytes);
            const canvas = new OffscreenCanvas(bitmap.width, bitmap.height).getContext('2d');
            canvas.drawImage(bitmap, 0, 0);
            return JSON.stringify(${JSON.stringify(points)}.map(([x, y]) =>
                [...canvas.getImageData(x, y, 1, 1).data].slice(0, 3)));
        })()`));
    }
}
