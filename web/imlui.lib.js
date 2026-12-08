// The JavaScript side of the modules that need the browser's own API: linked into every web build (--js-library,
// src/CMakeLists.txt). The C++ declarations are in src/wrap/: clipboard.cppm, pref_path.cppm, file_dialogs.cppm,
// user_file.cppm and drop_events.cppm.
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

    // ------------------------------------------------------------ copies of the user's files
    // A page gets files, not paths: those picked or dropped are copied into the file system (in memory), each pick's or
    // drop's in a folder of its own, where the app reads them by a path.
    $imluiFiles: {
        root: '/files',
        count: 0,
        // The number of a new folder in `root`, which isn't made yet. Frees the oldest ones, so that an app given file
        // after file doesn't keep them all. A script may have kept their paths, so only past 256 MB, and never the
        // newest.
        newFolder() {
            FS.mkdirTree(imluiFiles.root);
            const folders = FS.readdir(imluiFiles.root).filter((name) => /^\d+$/.test(name)).sort((a, b) => b - a);
            let total = 0;
            folders.forEach((name, i) => {
                const folder = `${imluiFiles.root}/${name}`;
                total += imluiFiles.size(folder);
                if (i > 0 && total > 256 * 2 ** 20) imluiFiles.remove(folder);
            });
            return ++imluiFiles.count;
        },
        entries: (folder) => FS.readdir(folder).filter((name) => name !== '.' && name !== '..')
            .map((name) => `${folder}/${name}`),
        size(path) {
            const { mode, size } = FS.stat(path);
            if (!FS.isDir(mode)) return size;
            return imluiFiles.entries(path).reduce((sum, entry) => sum + imluiFiles.size(entry), 0);
        },
        remove(path) {
            if (!FS.isDir(FS.stat(path).mode)) return FS.unlink(path);
            imluiFiles.entries(path).forEach(imluiFiles.remove);
            FS.rmdir(path);
        },
        // The bytes of `file`, or the errno that opening its copy fails with.
        async read(file) {
            // The memory of a WebAssembly app ends at 2 GB, and a script's string is there twice while it is read.
            if (file.size >= 2 ** 30) return {{{ cDefs.EFBIG }}};
            try {
                return new Uint8Array(await file.arrayBuffer());
            } catch (error) {
                console.warn(`imlui: '${file.name}' can't be read:`, error);
                return {{{ cDefs.EIO }}};
            }
        },
        // Copies `files` (File objects) and gives their paths. One that can't be read gets a path too, as on a desktop:
        // opening that fails with the reason, and the files that came with it aren't lost.
        async copy(files) {
            const contents = await Promise.all(files.map(imluiFiles.read));
            // Nothing waits from here on: no other copy frees this folder before it is filled.
            const folder = `${imluiFiles.root}/${imluiFiles.newFolder()}`;
            return files.map((file, i) => {
                // Several get a folder each: they may come from several folders and have one name.
                const own = files.length > 1 ? `${folder}/${i + 1}` : folder;
                const name = file.name.replace(/[\/\x00-\x1f]/g, '_');
                const path = `${own}/${/^\.{0,2}$/.test(name) ? 'file' : name}`;
                const content = contents[i];
                FS.mkdirTree(own);
                FS.writeFile(path, typeof content === 'number' ? '' : content, { canOwn: true });
                if (typeof content === 'number') {
                    FS.lookupPath(path).node.stream_ops = {
                        open(stream) {
                            FS.closeStream(stream.fd);
                            throw new FS.ErrnoError(content);
                        },
                    };
                }
                return path;
            });
        },
    },
    $imluiFiles__deps: ['$FS'],

    // ------------------------------------------------------------ file dialogs (imlui.platform.file_dialogs)
    // The number of the folder in /files for a file to save.
    imlui_web_new_folder__deps: ['$imluiFiles'],
    imlui_web_new_folder: () => imluiFiles.newFolder(),

    // Shows the browser's file picker and copies the files chosen. False when the browser refuses: a picker needs a
    // click or a key just before. Else imlui_web_files_picked() follows, once.
    imlui_web_pick_files__deps: ['$UTF8ToString', '$stringToNewUTF8', 'free', '$imluiFiles'],
    imlui_web_pick_files: (dialog, accept, many) => {
        const input = document.createElement('input');
        input.type = 'file';
        input.accept = UTF8ToString(accept);
        input.multiple = many;
        input.hidden = true;
        const answer = (paths, error) => {
            input.remove();
            const texts = [stringToNewUTF8(paths.join('\n')), stringToNewUTF8(error)];
            _imlui_web_files_picked(dialog, ...texts);
            texts.forEach((text) => _free(text));
        };
        input.oncancel = () => answer([], '');
        input.onchange = async () => {
            let paths = [];
            let error = '';
            try {
                paths = await imluiFiles.copy([...input.files]);
            } catch (e) {
                console.warn('imlui: the files chosen:', e);
                error = "the files chosen couldn't be copied to the app";
            }
            answer(paths, error);
        };
        document.body.append(input); // Safari forgets one that is nowhere
        try {
            input.showPicker(); // not click(): where that is refused (Safari, outside the click's own event) nothing says so
            return true;
        } catch (error) {
            console.warn('imlui: no file picker:', error);
            input.remove();
            return false;
        }
    },

    // ------------------------------------------------------------ the user's files (imlui.platform.user_file)
    // Writes the file at `path`, in memory, so the app can read it again, and downloads it under its name. 0, or an
    // errno.
    imlui_web_save_file__deps: ['$FS', '$UTF8ToString'],
    imlui_web_save_file: (pathText, data, size) => {
        try {
            const path = UTF8ToString(pathText);
            const slash = path.lastIndexOf('/');
            const bytes = HEAPU8.slice(data, data + size);
            FS.mkdirTree(path.slice(0, slash)); // not made yet, or freed (imluiFiles)
            if (FS.analyzePath(path).exists) FS.unlink(path); // may be one that can't be opened (imluiFiles)
            FS.writeFile(path, bytes, { canOwn: true });

            const link = document.createElement('a');
            // No type of its own: a browser may add that type's extension to the name.
            link.href = URL.createObjectURL(new Blob([bytes], { type: 'application/octet-stream' }));
            link.download = path.slice(slash + 1);
            link.click();
            setTimeout(() => URL.revokeObjectURL(link.href), 60000); // the download starts after click() returned
            return 0;
        } catch (error) {
            if (error instanceof FS.ErrnoError) return error.errno;
            console.warn('imlui: a file to download:', error);
            return error instanceof RangeError ? {{{ cDefs.ENOMEM }}} : {{{ cDefs.EIO }}};
        }
    },

    // ------------------------------------------------------------ drops (imlui.platform.drop_events)
    // Whether the app takes drops. SDL's listeners on the canvas do the rest, but for dropped files: SDL ends the drop
    // before it has read them and forgets where it was, so they come from here.
    imlui_web_accept_drops__deps: ['$stringToNewUTF8', 'free', '$imluiFiles'],
    imlui_web_accept_drops: (accept) => {
        const first = Module['imluiAcceptDrops'] === undefined;
        Module['imluiAcceptDrops'] = !!accept;
        if (!first) return;
        const canvas = Module['canvas'];
        // Copy: the browser's choice may be to move, and then the program the text comes from deletes it.
        const over = (event) => { event.dataTransfer.dropEffect = Module['imluiAcceptDrops'] ? 'copy' : 'none'; };
        canvas.addEventListener('dragenter', over, true);
        canvas.addEventListener('dragover', over, true);
        canvas.addEventListener('drop', async (event) => {
            if (!event.dataTransfer.files.length) return; // text
            // A folder looks like a file that can't be read, and only now can the browser tell.
            const files = [...event.dataTransfer.items]
                .filter((item) => item.kind === 'file' && !item.webkitGetAsEntry()?.isDirectory)
                .map((item) => item.getAsFile()).filter((file) => file);
            event.preventDefault();
            event.stopImmediatePropagation();
            canvas.dispatchEvent(new DragEvent('dragleave')); // for SDL the drag is over
            if (!files.length || !Module['imluiAcceptDrops']) return;
            const rect = canvas.getBoundingClientRect();
            const [x, y] = [event.clientX - rect.left, event.clientY - rect.top];
            let paths;
            try {
                paths = await imluiFiles.copy(files);
            } catch (error) {
                console.warn('imlui: the files dropped:', error);
                return;
            }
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
