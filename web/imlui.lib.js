// The JavaScript side of the modules that need the browser's own API: linked into every web build (--js-library,
// src/CMakeLists.txt). The C++ declarations are in src/wrap/clipboard.cppm, src/wrap/pref_path.cppm and
// src/wrap/drop_events.cppm.
addToLibrary({
    // ------------------------------------------------------------ storage (imlui.platform.pref_path)
    // The file system is in memory. A file of ui.storage is also a record of the IndexedDB database "imlui", its path
    // the key; imlui.pre.js puts them back before main() runs. Record by record, not Emscripten's IDBFS: that makes the
    // database equal to this page's files, so two apps of one site, or two tabs, would delete each other's.
    $imluiStorage: {
        db: null, // null: the browser gave none (a private window); the files last as long as the page
        open() {
            return new Promise((resolve, reject) => {
                const request = indexedDB.open('imlui', 1);
                request.onupgradeneeded = () => request.result.createObjectStore('files');
                request.onsuccess = () => resolve(request.result);
                request.onerror = () => reject(request.error);
            });
        },
        async load() {
            const db = await imluiStorage.open();
            const store = db.transaction('files').objectStore('files');
            const all = (request) => new Promise((resolve, reject) => {
                request.onsuccess = () => resolve(request.result);
                request.onerror = () => reject(request.error);
            });
            const [paths, files] = await Promise.all([all(store.getAllKeys()), all(store.getAll())]);
            paths.forEach((path, i) => {
                FS.mkdirTree(path.slice(0, path.lastIndexOf('/')));
                FS.writeFile(path, files[i]);
            });
            imluiStorage.db = db;
        },
    },
    $imluiStorage__deps: ['$FS'],

    // The file at `path` was written or removed: the database follows.
    imlui_web_persist__deps: ['$imluiStorage', '$FS', '$UTF8ToString', '$addRunDependency', '$removeRunDependency'],
    imlui_web_persist: (path) => {
        if (!imluiStorage.db) return;
        const name = UTF8ToString(path);
        const transaction = imluiStorage.db.transaction('files', 'readwrite');
        transaction.onabort = () => console.warn(`imlui: '${name}' isn't stored:`, transaction.error);
        const store = transaction.objectStore('files');
        if (FS.analyzePath(name).exists) store.put(FS.readFile(name), name);
        else store.delete(name);
    },

    // ------------------------------------------------------------ drops (imlui.platform.drop_events)
    // Whether the app takes drops. SDL's listeners on the canvas do the rest, but for dropped files: SDL ends the drop
    // before it has read them and forgets where it was, so they come from here. They stay in the file system (in
    // memory): the app may read a path at any time.
    imlui_web_accept_drops__deps: ['$FS', '$stringToNewUTF8', 'free'],
    imlui_web_accept_drops: (accept) => {
        const first = Module['imluiAcceptDrops'] === undefined;
        Module['imluiAcceptDrops'] = !!accept;
        if (!first) return;
        const canvas = Module['canvas'];
        let count = 0;
        const store = async (file) => {
            const folder = `/tmp/dropped/${++count}`; // one each: two files may have the same name
            try {
                const bytes = new Uint8Array(await file.arrayBuffer());
                FS.mkdirTree(folder);
                FS.writeFile(`${folder}/${file.name}`, bytes, { canOwn: true });
                return `${folder}/${file.name}`;
            } catch (error) {
                console.warn(`imlui: can't read the dropped '${file.name}' (a folder?):`, error);
                return null;
            }
        };
        // Copy: the browser's choice may be to move, and then the program the text comes from deletes it.
        const over = (event) => { event.dataTransfer.dropEffect = Module['imluiAcceptDrops'] ? 'copy' : 'none'; };
        canvas.addEventListener('dragenter', over, true);
        canvas.addEventListener('dragover', over, true);
        canvas.addEventListener('drop', async (event) => {
            const files = [...event.dataTransfer.files];
            if (!files.length) return; // text
            event.preventDefault();
            event.stopImmediatePropagation();
            canvas.dispatchEvent(new DragEvent('dragleave')); // for SDL the drag is over
            if (!Module['imluiAcceptDrops']) return;
            const rect = canvas.getBoundingClientRect();
            const [x, y] = [event.clientX - rect.left, event.clientY - rect.top];
            const paths = (await Promise.all(files.map(store))).filter((path) => path);
            if (!paths.length) return;
            const list = stringToNewUTF8(paths.map((path) => path + '\0').join(''));
            _imlui_web_dropped(x, y, list);
            _free(list);
        }, true);
    },

    // ------------------------------------------------------------ clipboard (imlui.platform.clipboard)
    imlui_web_copy__deps: ['$UTF8ToString'],
    imlui_web_copy: (text) => {
        // Only on https and localhost; the browser may refuse when the user did nothing just before.
        navigator.clipboard?.writeText(UTF8ToString(text))
            .catch((error) => console.warn('imlui: the browser refused the clipboard:', error));
    },

    // A page reads the clipboard only in a `paste` event, which comes after the keydown of Ctrl+V, if nothing prevented
    // it, and SDL prevents it. So this listener runs before SDL's, keeps the key from it until the text is here, and
    // gives it the key then. It also leaves the browser its own keys, which SDL would take too.
    imlui_web_listen__deps: ['$stringToNewUTF8', 'free'],
    imlui_web_listen: () => {
        if (Module['imluiListening']) return;
        Module['imluiListening'] = true;
        const elsewhere = (target) => target instanceof Element && target.closest('input, textarea, [contenteditable]');
        let held = null; // the key event waiting for its paste
        let replaying = false;
        const replay = () => {
            const event = held;
            held = null;
            if (!event) return;
            replaying = true;
            event.target.dispatchEvent(new KeyboardEvent('keydown', event));
            replaying = false;
        };
        window.addEventListener('keydown', (event) => {
            if (replaying || elsewhere(event.target)) return;
            const command = event.ctrlKey || event.metaKey;
            if (['F5', 'F11', 'F12'].includes(event.code) ||
                (command && event.shiftKey && ['KeyI', 'KeyJ'].includes(event.code))) {
                event.stopImmediatePropagation();
                return;
            }
            const paste = (command && !event.altKey && event.key.toLowerCase() === 'v') ||
                          (event.shiftKey && !command && event.code === 'Insert');
            if (!paste) return;
            event.stopImmediatePropagation();
            held = event;
            setTimeout(replay, 100); // no paste event came: the key alone
        }, true);
        window.addEventListener('paste', (event) => {
            if (elsewhere(event.target)) return;
            const text = event.clipboardData?.getData('text/plain');
            if (text) {
                const copy = stringToNewUTF8(text);
                _imlui_web_pasted(copy);
                _free(copy);
            }
            event.preventDefault();
            replay();
        }, true);
    },
});
