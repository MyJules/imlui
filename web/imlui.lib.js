// The JavaScript side of the modules that need the browser's own API: linked into every web build (--js-library,
// src/CMakeLists.txt). The C++ declarations are in src/wrap/: clipboard.cppm, pref_path.cppm, file_dialogs.cppm,
// user_file.cppm, drop_events.cppm, web_keyboard.cppm, text_input.cppm, web_page.cppm and
// host_loop.cppm.
addToLibrary({
    // ------------------------------------------------------------ storage (imlui.platform.pref_path)
    // The file system is in memory. A file of ui.storage is also a record of the IndexedDB database "imlui", its path
    // the key; imlui.pre.js puts them back before main() runs. Record by record, not Emscripten's IDBFS: that makes the
    // database equal to this page's files, so two apps of one site, or two tabs, would delete each other's.
    $imluiStorage: {
        works: false, // false: the browser gave no database (a private window); the files last as long as the page
        db: null,     // the connection; null while there is none (the browser closed it)
        opening: null,
        open() {
            return new Promise((resolve, reject) => {
                const request = indexedDB.open('imlui', 1);
                request.onupgradeneeded = () => request.result.createObjectStore('files');
                request.onsuccess = () => resolve(request.result);
                request.onerror = () => reject(request.error);
            });
        },
        use(db) {
            const gone = () => { if (imluiStorage.db === db) imluiStorage.db = null; };
            db.onclose = gone; // the browser's doing: the site's data was cleared, the disk failed
            db.onversionchange = () => { // another page deletes the database or opens a newer one: it waits for this
                db.close();
                gone();
            };
            imluiStorage.db = db;
            imluiStorage.works = true;
        },
        reopen() {
            return imluiStorage.opening ??= imluiStorage.open().then(imluiStorage.use)
                .finally(() => { imluiStorage.opening = null; });
        },
        // Stores the file as it is now, or that it's gone. Throws when the connection is closed.
        write(name) {
            const transaction = imluiStorage.db.transaction('files', 'readwrite');
            transaction.onabort = () => console.warn(`imlui: '${name}' isn't stored:`, transaction.error);
            const store = transaction.objectStore('files');
            if (FS.analyzePath(name).exists) store.put(FS.readFile(name), name);
            else store.delete(name);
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
            imluiStorage.use(db);
        },
    },
    $imluiStorage__deps: ['$FS'],

    // The file at `path` was written or removed: the database follows. The file itself is in memory already, so what
    // fails here is a warning. A connection the browser closed is opened again, once for each change.
    imlui_web_persist__deps: ['$imluiStorage', '$FS', '$UTF8ToString', '$addRunDependency', '$removeRunDependency'],
    imlui_web_persist: (path) => {
        if (!imluiStorage.works) return;
        const name = UTF8ToString(path);
        try {
            if (imluiStorage.db) return imluiStorage.write(name);
        } catch (error) { // closed, its event still to come
            if (error.name !== 'InvalidStateError') return console.warn(`imlui: '${name}' isn't stored:`, error);
        }
        imluiStorage.reopen().then(() => imluiStorage.write(name))
            .catch((error) => console.warn(`imlui: '${name}' isn't stored:`, error));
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

    // ------------------------------------------------------------ the on-screen keyboard (imlui.platform.web_keyboard)
    // A browser shows its keyboard for a field of the page: this one, which nobody sees. It holds what the app's text
    // input does, so that the keyboard can correct words and suggest others.
    $imluiKeyboard: {
        field: null, // an element, while the app wants a keyboard
        multiline: false,
        known: '', // what the app knows the field to hold: state()
        attributes: '',
        touch: false, // the user's last press was no mouse's
        inset: 0,
        listening: false,
        owns: (element) => !!element && element === imluiKeyboard.field,
        focused: () => imluiKeyboard.owns(document.activeElement),
        state() {
            const { value, selectionStart, selectionEnd } = imluiKeyboard.field;
            return `${selectionStart} ${selectionEnd} ${value}`;
        },
        // Tells the app, but not what it set itself: it may have gone on since, and would take that back.
        changed() {
            if (imluiKeyboard.focused() && imluiKeyboard.state() !== imluiKeyboard.known) _imlui_web_keyboard_changed();
        },
        // A field of its own for each kind of keyboard: a browser may keep the one it shows when the attributes change.
        make(password, attributes) {
            // For an <input> Chrome puts a bar of passwords, cards and addresses over the keyboard.
            const field = document.createElement(password ? 'input' : 'textarea');
            if (password) field.type = 'password';
            for (const [name, value] of Object.entries(attributes)) field.setAttribute(name, value);
            field.setAttribute('aria-label', 'Text');
            field.tabIndex = -1;
            // At the top, where no browser scrolls the page to show it; 16px, or Safari zooms in; `pre`, or a long text
            // is laid out as a line for each letter.
            field.style.cssText = 'position: fixed; top: 0; left: 0; width: 1px; height: 1px; padding: 0; border: 0;' +
                'margin: 0; opacity: 0; pointer-events: none; resize: none; overflow: hidden; white-space: pre;' +
                'font-size: 16px';
            field.addEventListener('input', imluiKeyboard.changed);
            field.addEventListener('blur', () => {
                // Not when the app let go of it, nor when the user went to another tab.
                if (imluiKeyboard.owns(field) && document.hasFocus()) _imlui_web_keyboard_hidden();
            });
            return field;
        },
        replace(field) {
            const old = imluiKeyboard.field;
            imluiKeyboard.field = field; // first: the old one's blur is no one's news
            if (field) {
                document.body.append(field);
                field.focus({ preventScroll: true }); // before the old one goes: the keyboard stays up
            }
            old?.remove();
        },
        measure() {
            const view = window.visualViewport;
            const covered = view.scale > 1.01 ? 0 : Math.round(innerHeight - view.height - view.offsetTop);
            const inset = Math.max(0, covered);
            if (inset === imluiKeyboard.inset) return;
            imluiKeyboard.inset = inset;
            _imlui_web_keyboard_inset(inset);
        },
    },

    imlui_web_keyboard_listen__deps: ['$imluiKeyboard', 'imlui_web_is_mobile'],
    imlui_web_keyboard_listen: () => {
        if (imluiKeyboard.listening) return;
        imluiKeyboard.listening = true;
        imluiKeyboard.touch = _imlui_web_is_mobile();
        window.addEventListener('pointerdown', ({ pointerType }) => {
            imluiKeyboard.touch = pointerType !== 'mouse';
        }, true);
        // A press on the canvas would take the focus from the field, and the keyboard would go.
        Module['canvas'].addEventListener('mousedown', (event) => {
            if (imluiKeyboard.focused()) event.preventDefault();
        });
        // Safari shows the keyboard only for a focus() in an event like this one, also of the field that has the focus.
        window.addEventListener('touchend', () => {
            if (imluiKeyboard.inset === 0) imluiKeyboard.field?.focus({ preventScroll: true });
        });
        document.addEventListener('selectionchange', imluiKeyboard.changed);
        window.visualViewport?.addEventListener('resize', imluiKeyboard.measure);
        window.visualViewport?.addEventListener('scroll', imluiKeyboard.measure);
    },

    imlui_web_keyboard_show__deps: ['$imluiKeyboard', '$UTF8ToString'],
    imlui_web_keyboard_show: (mode, enterKey, capitalize, autocorrect, multiline, password, signedNumber) => {
        if (!imluiKeyboard.touch) { // a mouse, and so a keyboard: SDL has its keys
            imluiKeyboard.replace(null);
            return;
        }
        // The number pads of iPhones and iPads have no minus.
        const noMinus = signedNumber && /iPhone|iPad|Macintosh/.test(navigator.userAgent);
        const attributes = {
            inputmode: noMinus ? 'text' : UTF8ToString(mode),
            enterkeyhint: UTF8ToString(enterKey),
            autocapitalize: UTF8ToString(capitalize),
            autocorrect: autocorrect ? 'on' : 'off',
            spellcheck: !!autocorrect,
        };
        if (!autocorrect) attributes.autocomplete = 'off';
        const all = JSON.stringify([attributes, multiline, password]);
        // The same one, focused: the keyboard is up, or on its way.
        if (imluiKeyboard.focused() && all === imluiKeyboard.attributes && imluiKeyboard.inset > 0) return;
        imluiKeyboard.attributes = all;
        imluiKeyboard.multiline = multiline;
        imluiKeyboard.replace(imluiKeyboard.make(password, attributes));
    },
    imlui_web_keyboard_hide__deps: ['$imluiKeyboard'],
    imlui_web_keyboard_hide: () => imluiKeyboard.replace(null),
    imlui_web_keyboard_up__deps: ['$imluiKeyboard'],
    imlui_web_keyboard_up: () => !!imluiKeyboard.field,

    // The field's text and selection, which C++ counts in bytes.
    imlui_web_keyboard_set__deps: ['$imluiKeyboard', '$UTF8ToString'],
    imlui_web_keyboard_set: (textPointer, start, end) => {
        const { field } = imluiKeyboard;
        // A field's lines end with a line feed, whatever it is given.
        const text = (bytes) => (bytes ? UTF8ToString(textPointer, bytes).replace(/\r\n?/g, '\n') : '');
        const whole = text(Infinity);
        if (field.value !== whole) field.value = whole;
        field.setSelectionRange(text(start).length, text(end).length);
        imluiKeyboard.known = imluiKeyboard.state();
    },
    imlui_web_keyboard_get__deps: ['$imluiKeyboard', '$stringToNewUTF8', '$lengthBytesUTF8'],
    imlui_web_keyboard_get: (start, end) => {
        const { field, multiline } = imluiKeyboard;
        const { selectionStart, selectionEnd } = field;
        imluiKeyboard.known = imluiKeyboard.state();
        // Lines pasted into a field of one line: as ImGui's own paste.
        const value = multiline ? field.value : field.value.replaceAll('\n', ' ');
        {{{ makeSetValue('start', 0, 'lengthBytesUTF8(value.slice(0, selectionStart))', 'i32') }}};
        {{{ makeSetValue('end', 0, 'lengthBytesUTF8(value.slice(0, selectionEnd))', 'i32') }}};
        return stringToNewUTF8(value);
    },

    // A phone or a tablet: its user has a finger and no mouse (imlui.platform.host_loop).
    imlui_web_is_mobile: () => matchMedia('(hover: none) and (pointer: coarse)').matches,

    // ------------------------------------------------------------ the page (imlui.platform.web_page)
    // CSS alone knows what the screen covers, so two hidden boxes are as large as the corners it covers.
    imlui_web_watch_insets: () => {
        if (document.getElementById('imlui-insets')) return;
        const probe = document.createElement('div');
        probe.id = 'imlui-insets';
        probe.style.cssText = 'position: fixed; top: 0; left: 0; visibility: hidden; pointer-events: none;';
        const corner = (width, height) => {
            const box = document.createElement('div');
            box.style.cssText = 'position: absolute;' +
                `width: env(safe-area-inset-${width}, 0px); height: env(safe-area-inset-${height}, 0px);`;
            probe.append(box);
            return box;
        };
        const [topLeft, bottomRight] = [corner('left', 'top'), corner('right', 'bottom')];
        document.documentElement.append(probe); // SDL hides what is in the body
        const report = () => _imlui_web_insets_changed(topLeft.offsetHeight, bottomRight.offsetWidth,
                                                       bottomRight.offsetHeight, topLeft.offsetWidth);
        const observer = new ResizeObserver(report);
        observer.observe(topLeft);
        observer.observe(bottomRight);
        report();
    },
    // The canvas's WebGL context, which the browser may take away. It gives it back only if the event is prevented, and
    // may not even then: the page says so after a few seconds (Module.onGraphicsLost, index.html.in).
    imlui_web_watch_graphics: (on) => {
        const first = Module['imluiGraphics'] === undefined;
        Module['imluiGraphics'] = !!on;
        if (!first) return;
        const canvas = Module['canvas'];
        let late = 0;
        let told = false;
        canvas.addEventListener('webglcontextlost', (event) => {
            if (!Module['imluiGraphics']) return;
            event.preventDefault();
            clearTimeout(late);
            late = setTimeout(() => {
                told = true;
                Module['onGraphicsLost']?.(true);
            }, 3000);
            _imlui_web_graphics_changed(true);
        });
        canvas.addEventListener('webglcontextrestored', () => {
            clearTimeout(late);
            if (told) Module['onGraphicsLost']?.(false);
            told = false;
            if (Module['imluiGraphics']) _imlui_web_graphics_changed(false);
        });
    },
    imlui_web_set_color: (rgb) => {
        const color = `#${rgb.toString(16).padStart(6, '0')}`;
        let meta = document.querySelector('meta[name=theme-color]');
        if (!meta) {
            meta = document.createElement('meta');
            meta.name = 'theme-color';
            document.head.append(meta);
        }
        meta.content = color;
        document.body.style.backgroundColor = color; // what shows beside the canvas while the page changes size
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
    imlui_web_listen__deps: ['$stringToNewUTF8', 'free', '$imluiKeyboard'],
    imlui_web_listen: () => {
        if (Module['imluiListening']) return;
        Module['imluiListening'] = true;
        const elsewhere = (target) => !imluiKeyboard.owns(target) &&
            target instanceof Element && target.closest('input, textarea, [contenteditable]');
        // A key that changes the keyboard's field: the app gets the text from there, not from SDL too.
        const types = (event) => imluiKeyboard.owns(event.target) && !event.ctrlKey && !event.metaKey &&
            (event.isComposing || event.keyCode === 229 || event.key?.length === 1 ||
             ['Backspace', 'Delete'].includes(event.key) ||
             (event.key === 'Enter' && imluiKeyboard.multiline));
        let held = null; // the key event waiting for its paste
        let replaying = false;
        // An on-screen keyboard's keys (Enter) say nothing about where they are, and SDL ignores those: this one does.
        const withCode = (event) => {
            if (event.code || !event.key || event.key.length === 1 || event.key === 'Unidentified') return false;
            const { type, key, target, shiftKey } = event;
            const code = ['Shift', 'Control', 'Alt', 'Meta'].includes(key) ? key + 'Left' : key;
            event.stopImmediatePropagation();
            replaying = true;
            target.dispatchEvent(new KeyboardEvent(type, { key, code, shiftKey, bubbles: true, cancelable: true }));
            replaying = false;
            return true;
        };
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
            if (types(event)) {
                event.stopImmediatePropagation();
                return;
            }
            if (imluiKeyboard.owns(event.target)) {
                // The app does what they do: no new line there, nor a caret moved by the field's own lines.
                if (['Enter', 'Home', 'End', 'PageUp', 'PageDown'].includes(event.key)) event.preventDefault();
                if (withCode(event)) return;
            }
            const command = event.ctrlKey || event.metaKey;
            if (['F5', 'F11', 'F12'].includes(event.code) ||
                (command && event.shiftKey && ['KeyI', 'KeyJ'].includes(event.code))) {
                event.stopImmediatePropagation();
                return;
            }
            const paste = (command && !event.altKey && event.key?.toLowerCase() === 'v') ||
                          (event.shiftKey && !command && event.code === 'Insert');
            if (!paste) return;
            event.stopImmediatePropagation();
            if (imluiKeyboard.owns(event.target)) return; // the browser pastes into the keyboard's field
            held = event;
            setTimeout(replay, 100); // no paste event came: the key alone
        }, true);
        window.addEventListener('keypress', (event) => { if (types(event)) event.stopImmediatePropagation(); }, true);
        // Every key's release goes to SDL: it may have been pressed before the field had the focus.
        window.addEventListener('keyup', (event) => {
            if (!replaying && imluiKeyboard.owns(event.target)) withCode(event);
        }, true);
        window.addEventListener('paste', (event) => {
            if (elsewhere(event.target)) return;
            const text = event.clipboardData?.getData('text/plain');
            if (text) {
                const copy = stringToNewUTF8(text);
                _imlui_web_pasted(copy);
                _free(copy);
            }
            if (imluiKeyboard.owns(event.target)) return; // the browser does it
            event.preventDefault();
            replay();
        }, true);
    },
});
