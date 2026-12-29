// The gallery feature's JavaScript side (platform/web.cpp in this folder's parent): what is saved is a download.
addToLibrary({
    imlui_web_gallery_save__deps: ['$UTF8ToString'],
    imlui_web_gallery_save: (name, data, size) => {
        const link = document.createElement('a');
        // No type of its own: a browser may add that type's extension to the name.
        link.href = URL.createObjectURL(new Blob([HEAPU8.slice(data, data + size)], { type: 'application/octet-stream' }));
        link.download = UTF8ToString(name);
        link.click();
        setTimeout(() => URL.revokeObjectURL(link.href), 60000); // the download starts after click() returned
    },
});
