// Tests for web/imlui.lib.js in Node.js (web.library): its functions with the browser's parts faked.
//   node web_library_test.mjs <imlui.lib.js>
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import vm from 'node:vm';

const source = readFileSync(process.argv[2], 'utf8').replace(/\{\{\{.*?\}\}\}/g, '0'); // Emscripten's macros

/** The library's functions and objects as globals, as Emscripten links them, with `globals` around them. */
function load(globals) {
    const context = vm.createContext({ setTimeout, clearTimeout, ...globals });
    context.addToLibrary = (library) => {
        for (const [name, value] of Object.entries(library))
            if (!name.includes('__')) context[name.replace(/^\$/, '')] = value;
    };
    vm.runInContext(source, context);
    return context;
}

/** One database that outlives its connections, the files of a page, and what the page warned about. */
function storagePage() {
    const page = { stored: new Map(), files: new Map(), connections: [], warnings: [], openFails: false };
    const connect = () => {
        const db = {
            closed: false,
            close() { db.closed = true; },
            transaction() {
                if (db.closed) throw new DOMException('The database connection is closing.', 'InvalidStateError');
                const request = (result) => {
                    const it = { result };
                    queueMicrotask(() => it.onsuccess?.());
                    return it;
                };
                return {
                    objectStore: () => ({
                        put: (bytes, name) => page.stored.set(name, bytes),
                        delete: (name) => page.stored.delete(name),
                        getAllKeys: () => request([...page.stored.keys()]),
                        getAll: () => request([...page.stored.values()]),
                    }),
                };
            },
        };
        page.connections.push(db);
        return db;
    };
    page.lib = load({
        indexedDB: {
            open() {
                const request = {};
                setImmediate(() => {
                    if (page.openFails) {
                        request.error = new DOMException('No.', 'UnknownError');
                        request.onerror();
                    } else {
                        request.result = connect();
                        request.onsuccess();
                    }
                });
                return request;
            },
        },
        FS: {
            analyzePath: (name) => ({ exists: page.files.has(name) }),
            readFile: (name) => {
                const bytes = page.files.get(name);
                if (bytes instanceof Error) throw bytes;
                return bytes;
            },
        },
        UTF8ToString: (name) => name,
        console: { warn: (...args) => page.warnings.push(args.join(' ')) },
    });
    page.save = (name, bytes) => {
        page.files.set(name, bytes);
        page.lib.imlui_web_persist(name);
    };
    page.settle = () => new Promise((resolve) => setTimeout(resolve, 20));
    return page;
}

test('a file is stored and removed', async () => {
    const page = storagePage();
    page.save('/early', 'x'); // no database yet
    await page.lib.imluiStorage.load();
    page.save('/a', 'one');
    assert.equal(page.stored.get('/a'), 'one');
    page.files.delete('/a');
    page.lib.imlui_web_persist('/a');
    assert.equal(page.stored.size, 0);
    assert.deepEqual(page.warnings, []);
});

test('a connection the browser closed is opened again, once', async () => {
    const page = storagePage();
    await page.lib.imluiStorage.load();
    page.connections[0].close(); // its event is still to come
    page.save('/a', 'one');
    page.save('/b', 'two');
    page.connections[0].onclose();
    await page.settle();
    assert.deepEqual([...page.stored], [['/a', 'one'], ['/b', 'two']]);
    assert.equal(page.connections.length, 2);

    page.connections[1].close();
    page.connections[1].onclose();
    page.save('/a', 'three');
    await page.settle();
    assert.equal(page.stored.get('/a'), 'three');
    assert.deepEqual(page.warnings, []);
});

test('the connection closes for another page that deletes the database', async () => {
    const page = storagePage();
    await page.lib.imluiStorage.load();
    page.connections[0].onversionchange();
    assert.ok(page.connections[0].closed);
    page.save('/a', 'one');
    await page.settle();
    assert.equal(page.stored.get('/a'), 'one');
});

test('what can\'t be stored is a warning, never an exception', async () => {
    const page = storagePage();
    await page.lib.imluiStorage.load();
    page.save('/a', new Error('unreadable'));
    assert.equal(page.warnings.length, 1);
    page.connections[0].close();
    page.openFails = true;
    page.save('/b', 'two');
    await page.settle();
    assert.equal(page.warnings.length, 2);
    assert.match(page.warnings[1], /'\/b' isn't stored/);
    page.openFails = false; // and the next change tries again
    page.save('/b', 'two');
    await page.settle();
    assert.equal(page.stored.get('/b'), 'two');
});

/** A page with a canvas and the keyboard's field focused for a finger, and how often the app heard it went. */
function keyboardPage() {
    const page = { hidden: 0, focused: null };
    const element = (tagName) => {
        const it = new EventTarget();
        Object.assign(it, {
            tagName, style: {}, setAttribute() {}, remove() {},
            focus() {
                if (page.focused === it) return;
                const was = page.focused;
                page.focused = it;
                was?.dispatchEvent(Object.assign(new Event('blur'), { relatedTarget: it }));
            },
        });
        return it;
    };
    page.canvas = element('canvas');
    page.window = new EventTarget();
    page.finger = (type, touches) => page.window.dispatchEvent(Object.assign(new Event(type), { touches }));
    page.lib = load({
        window: page.window,
        document: {
            createElement: element,
            body: { append() {} },
            hasFocus: () => true,
            get activeElement() { return page.focused; },
            addEventListener() {},
        },
        navigator: { userAgent: 'Android' },
        Module: { canvas: page.canvas },
        UTF8ToString: (text) => text,
        _imlui_web_is_mobile: () => true,
        _imlui_web_keyboard_hidden: () => { page.hidden += 1; },
    });
    page.lib.imlui_web_keyboard_listen();
    page.lib.imlui_web_keyboard_show('text', 'done', 'none', false, false, false, false);
    page.field = page.focused;
    return page;
}

test('a finger held on the canvas keeps the keyboard when Chrome focuses the canvas for its long press', () => {
    const page = keyboardPage();
    assert.equal(page.field.tagName, 'textarea'); // the faked createElement's name
    page.finger('touchstart', [{}]);
    page.canvas.focus(); // Chrome's long press
    assert.equal(page.focused, page.field);
    assert.equal(page.hidden, 0);
    page.finger('touchend', []);

    page.canvas.focus(); // no finger down: the field lost the focus, the keyboard goes
    assert.equal(page.hidden, 1);
});

test('a lost WebGL context is asked back, and the page told when it stays away', () => {
    let timer = null; // the one the page has at most
    const wait = () => { timer?.(); timer = null; };
    const canvas = new EventTarget();
    const told = [];
    const changes = [];
    const lib = load({
        setTimeout: (call) => { timer = call; return 1; },
        clearTimeout: (id) => { if (id === 1) timer = null; },
        Module: { canvas, onGraphicsLost: (lost) => told.push(lost) },
        _imlui_web_graphics_changed: (lost) => changes.push(lost),
    });
    const send = (type) => {
        const event = new Event(type, { cancelable: true });
        canvas.dispatchEvent(event);
        return event;
    };
    lib.imlui_web_watch_graphics(1);
    assert.ok(send('webglcontextlost').defaultPrevented, 'or the browser never gives it back');
    send('webglcontextrestored');
    wait();
    assert.deepEqual(changes, [true, false]);
    assert.deepEqual(told, []);

    send('webglcontextlost');
    wait();
    assert.deepEqual(told, [true]);
    send('webglcontextrestored');
    assert.deepEqual(told, [true, false]);

    lib.imlui_web_watch_graphics(0); // the window closed
    send('webglcontextlost');
    assert.equal(changes.length, 4);
});

/** A keyboard event as a browser makes one, with the fields the library reads. */
class KeyboardEvent extends Event {
    constructor(type, init = {}) {
        super(type, { bubbles: true, cancelable: true });
        this.key = init.key ?? '';
        this.code = init.code ?? '';
        this.keyCode = init.keyCode ?? 0;
        for (const flag of ['ctrlKey', 'metaKey', 'altKey', 'shiftKey', 'isComposing']) this[flag] = !!init[flag];
    }
}

/** A page with the keys' listeners, a desktop's (no keyboard field), and what SDL's own listener after them saw. */
function keysPage() {
    const page = { window: new EventTarget(), sdl: [], pasted: [] };
    page.lib = load({
        window: page.window,
        Element: class {},
        KeyboardEvent,
        Module: {},
        stringToNewUTF8: (text) => text,
        _free() {},
        _imlui_web_pasted: (text) => page.sdl.push(`pasted ${text}`),
    });
    page.lib.imlui_web_listen();
    page.window.addEventListener('keydown', ({ key, ctrlKey }) => page.sdl.push(`down ${ctrlKey ? 'Ctrl+' : ''}${key}`));
    page.window.addEventListener('keyup', ({ key }) => page.sdl.push(`up ${key}`));
    const key = (type, name, code, ctrl) => page.window.dispatchEvent(
        new KeyboardEvent(type, { key: name, code, ctrlKey: ctrl, keyCode: name.toUpperCase().charCodeAt(0) }));
    page.down = (name, code, ctrl = false) => key('keydown', name, code, ctrl);
    page.up = (name, code, ctrl = false) => key('keyup', name, code, ctrl);
    page.paste = (text) => {
        const event = new Event('paste', { cancelable: true });
        event.clipboardData = { getData: () => text };
        page.window.dispatchEvent(event);
    };
    page.wait = () => new Promise((resolve) => setTimeout(resolve, 150));
    return page;
}

test('a paste\'s key waits for the paste event, and goes to SDL after the text', async () => {
    const page = keysPage();
    page.down('Control', 'ControlLeft', true);
    page.down('v', 'KeyV', true);
    assert.deepEqual(page.sdl, ['down Ctrl+Control']); // held
    page.paste('text');
    page.up('v', 'KeyV', true);
    page.up('Control', 'ControlLeft');
    await page.wait();
    assert.deepEqual(page.sdl, ['down Ctrl+Control', 'pasted text', 'down Ctrl+v', 'up v', 'up Control']);
});

test('Ctrl+V let go before the wait ends, with no paste event, keeps its order: V isn\'t left pressed', async () => {
    const page = keysPage();
    page.down('Control', 'ControlLeft', true);
    page.down('v', 'KeyV', true);
    page.up('v', 'KeyV', true);
    page.up('Control', 'ControlLeft');
    assert.deepEqual(page.sdl, ['down Ctrl+Control', 'down Ctrl+v', 'up v', 'up Control']);
    await page.wait(); // and nothing comes after
    assert.equal(page.sdl.length, 4);
});

test('a key pressed while a paste\'s key waits comes after it', async () => {
    const page = keysPage();
    page.down('Control', 'ControlLeft', true);
    page.down('v', 'KeyV', true);
    page.down('c', 'KeyC', true);
    assert.deepEqual(page.sdl, ['down Ctrl+Control', 'down Ctrl+v', 'down Ctrl+c']);
    page.up('c', 'KeyC', true);
    page.up('v', 'KeyV', true);
    page.up('Control', 'ControlLeft');
    await page.wait();
    assert.deepEqual(page.sdl.slice(3), ['up c', 'up v', 'up Control']);
});
