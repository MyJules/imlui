// Linked into every web build (--pre-js, src/CMakeLists.txt): the stored files are in the file system before main()
// runs, so a script reads ui.storage at its top level as on the desktop. The rest is in imlui.lib.js.
Module['preRun'] = [Module['preRun'] ?? []].flat();
Module['preRun'].push(() => {
    if (typeof indexedDB === 'undefined') return;
    addRunDependency('imlui-storage');
    imluiStorage.load()
        .catch((error) => console.warn('imlui: no storage, files last as long as the page:', error))
        .finally(() => removeRunDependency('imlui-storage'));
});
