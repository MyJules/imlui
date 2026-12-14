// The filedialogs feature's JavaScript side (src/imlui/features/filedialogs/CMakeLists.txt: --js-library on the
// feature's target, so only a page whose program links the feature has it): the browser's file picker, and the
// download of a file written. The copies of the user's files are the core's $imluiFiles (web/imlui.lib.js), which the
// drops use too. The C++ declarations: platform.cppm and user_file.cppm in this folder's parent.
addToLibrary({
    // ------------------------------------------------------------ file dialogs (imlui.features.filedialogs.backends.gui)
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

    // ------------------------------------------------------------ the user's files (imlui.features.filedialogs.user_file)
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
});
