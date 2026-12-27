// The video feature's JavaScript side (src/imlui/features/video/CMakeLists.txt: --js-library on the feature's target,
// so only a page whose program links the feature has it): the browser's own <video> elements, which nobody sees, and their
// pictures in textures of the app's WebGL context. The C++ declarations: playback/browser.cpp in this folder's parent.
addToLibrary({
    $imluiVideo: {
        all: {}, // the videos, by the number C++ knows each by
        count: 0,

        // Tells the app that there is something to look at: it renders a frame.
        changed: () => _imlui_web_video_changed(),

        // `source`: a URL, or a Blob, which gets one for as long as the video lives.
        open(source) {
            const element = document.createElement('video');
            const video = {
                element,
                blob: typeof source === 'string' ? '' : URL.createObjectURL(source),
                gone: new AbortController(), // takes the listeners with it
                start: 0,       // seconds: a place asked for before there was one to go to
                opened: false,
                wants: false,   // the app has it play
                held: false,    // paused by the browser because nobody sees the page: goes on when somebody does
                seen: true,     // the app shows it
                fresh: false,   // its picture isn't in the texture yet
                shown: -1,      // the place of the one that is, where the browser doesn't tell of new ones
                texture: 0,     // its name in GL.textures
                ended: false,   // news for the app, as the next three
                stopped: false,
                refused: false,
                seekRefused: false,
                error: '',
            };
            const { signal } = video.gone;
            const on = (type, handler) => element.addEventListener(type, handler, { signal });
            const picture = () => {
                video.fresh = true;
                if (video.seen) imluiVideo.changed();
            };
            on('loadedmetadata', () => {
                video.opened = true;
                if (video.start > 0) imluiVideo.seek(video, video.start);
                imluiVideo.changed();
            });
            // Another size, or a length that was a guess, or something to play again, or nothing, or more is loaded.
            for (const type of ['resize', 'durationchange', 'waiting', 'playing', 'progress', 'suspend'])
                on(type, imluiVideo.changed);
            on('loadeddata', picture);
            on('seeked', picture);
            on('ended', () => {
                if (!video.wants) return; // a paused one that was sent to its end
                video.wants = false;
                video.ended = true;
                imluiVideo.changed();
            });
            on('pause', () => {
                if (element.paused && !element.ended && !element.error) imluiVideo.interrupted(video, false);
            });
            on('error', () => imluiVideo.failed(video, video.blob ? '' : source));
            document.addEventListener('visibilitychange', () => {
                if (document.hidden || !video.held) return;
                video.held = false;
                imluiVideo.play(video);
            }, { signal });
            document.addEventListener('webglcontextlost', () => { // the texture is gone with it
                imluiVideo.forget(video);
                video.fresh = true;
            }, { signal, capture: true });
            if (element.requestVideoFrameCallback) {
                const next = () => { video.frame = element.requestVideoFrameCallback(() => { picture(); next(); }); };
                next();
            }
            element.playsInline = true; // an iPhone plays others in full screen
            element.preload = 'auto';
            if (!video.blob) element.crossOrigin = 'anonymous'; // or WebGL may not have the pictures of another site's
            element.src = video.blob || source;
            const number = ++imluiVideo.count;
            imluiVideo.all[number] = video;
            return number;
        },

        // Up to where the video is loaded, from its place on.
        loaded(video) {
            const { currentTime, buffered, duration } = video.element;
            if (video.blob) return duration;
            for (let i = 0; i < buffered.length; ++i)
                if (buffered.start(i) <= currentTime && buffered.end(i) > currentTime) return buffered.end(i);
            return currentTime;
        },

        // The type of the file that begins with `bytes`, for its Blob: Safari wants to be told, the others look at the
        // bytes themselves. '' for one that isn't here: the browser finds out.
        mediaType(bytes) {
            const start = String.fromCharCode(...bytes.subarray(0, 512));
            return [
                [/^.{4}ftypM4[AB]/s, 'audio/mp4'],
                [/^.{4}ftyp/s, 'video/mp4'],
                [/^\x1aE\xdf\xa3/, 'video/webm'],
                [/^OggS.*\x80theora/s, 'video/ogg'],
                [/^OggS/, 'audio/ogg'],
                [/^RIFF.{4}WAVE/s, 'audio/wav'],
                [/^fLaC/, 'audio/flac'],
                [/^ID3|^\xff[\xe2\xe3\xf2\xf3\xfa\xfb]/, 'audio/mpeg'],
            ].find(([begins]) => begins.test(start))?.[1] ?? '';
        },

        // Whether there is a place to go to: not in a live stream, nor from a server that gives no parts of a file.
        seekable({ element: { seekable } }) {
            for (let i = 0; i < seekable.length; ++i) if (seekable.end(i) > seekable.start(i)) return true;
            return false;
        },

        // False where the source can't go there. Asked all the same, Chrome would play it from the start again.
        seek(video, place) {
            const { element } = video;
            const can = imluiVideo.seekable(video) ||
                (place === 0 && element.seekable.length > 0); // the start alone, for a loop
            if (can) element.currentTime = place;
            else video.seekRefused = true;
            return can;
        },

        play(video) {
            // Rejected too when a pause or an error comes first, which is no news.
            video.element.play()?.catch((error) => {
                if (error.name === 'NotAllowedError' && video.element.paused) imluiVideo.interrupted(video, true);
            });
        },

        // It doesn't play, and the app didn't pause it: the browser, or its user with a media key.
        interrupted(video, refused) {
            if (!video.wants) return;
            if (document.hidden) {
                video.held = true;
                return;
            }
            video.wants = false;
            video.stopped = true;
            video.refused = refused;
            imluiVideo.changed();
        },

        // An element says only that it can't, so a URL (not '') is asked for once more, to say why.
        async failed(video, url) {
            if (video.error) return; // there was no file
            const { code, message } = video.element.error;
            let why = '';
            if (code === 2) why = 'the connection was lost';
            else if (url && !video.opened) why = await imluiVideo.unreachable(url, video.gone.signal);
            if (video.gone.signal.aborted) return;
            video.error = why ||
                'not a video or sound this browser can read, or damaged' + (message && ` (${message})`);
            imluiVideo.changed();
        },

        // What keeps the page from reading `url`; '' when nothing does.
        async unreachable(url, gone) {
            const enough = new AbortController(); // the answer's first bytes are
            const signal = enough.signal;
            const stop = () => enough.abort();
            gone.addEventListener('abort', stop);
            const late = setTimeout(stop, 10000);
            try {
                const { ok, status } = await fetch(url, { signal });
                return ok ? '' : `the server answers ${status}`;
            } catch {
                try {
                    await fetch(url, { signal, mode: 'no-cors' });
                    return 'its server doesn\'t let other sites\' pages read it (CORS: no Access-Control-Allow-Origin' +
                        ' for this page in its answer)';
                } catch {
                    return 'no connection, or the browser blocks the address';
                }
            } finally {
                clearTimeout(late);
                gone.removeEventListener('abort', stop);
                stop();
            }
        },

        // The texture with the picture of this moment.
        picture(video, maxSize) {
            const { element } = video;
            const { videoWidth, videoHeight } = element;
            const gl = GL.currentContext.GLctx; // the app's only one
            if (!element.requestVideoFrameCallback && element.currentTime !== video.shown) video.fresh = true;
            // 2, HAVE_CURRENT_DATA: there is a picture. While it seeks the one before stays.
            if (!video.fresh || element.readyState < 2 || !videoWidth || gl.isContextLost()) return video.texture;
            video.fresh = false;
            video.shown = element.currentTime;
            if (maxSize && Math.max(videoWidth, videoHeight) > maxSize) return video.texture;
            const { TEXTURE_2D, RGBA, UNSIGNED_BYTE, TEXTURE_MIN_FILTER, LINEAR } = gl;
            const made = !video.texture;
            if (made) {
                const texture = gl.createTexture();
                video.texture = texture.name = GL.getNewId(GL.textures);
                GL.textures[video.texture] = texture;
            }
            gl.bindTexture(TEXTURE_2D, GL.textures[video.texture]);
            if (made) gl.texParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, LINEAR); // it has no smaller copies
            // Upright: the browser turns a phone's recording, and says its size as it is seen.
            gl.texImage2D(TEXTURE_2D, 0, RGBA, RGBA, UNSIGNED_BYTE, element);
            gl.bindTexture(TEXTURE_2D, null);
            video.size = [videoWidth, videoHeight];
            return video.texture;
        },

        // The texture's pixels, for a picture taken. No other site's video gets this far without its leave (CORS).
        read(video, pixels) {
            const gl = GL.currentContext.GLctx;
            if (gl.isContextLost()) return false;
            const { FRAMEBUFFER, FRAMEBUFFER_BINDING, COLOR_ATTACHMENT0, TEXTURE_2D, RGBA, UNSIGNED_BYTE } = gl;
            const before = gl.getParameter(FRAMEBUFFER_BINDING);
            const target = gl.createFramebuffer();
            gl.bindFramebuffer(FRAMEBUFFER, target);
            gl.framebufferTexture2D(FRAMEBUFFER, COLOR_ATTACHMENT0, TEXTURE_2D, GL.textures[video.texture], 0);
            const complete = gl.checkFramebufferStatus(FRAMEBUFFER) === gl.FRAMEBUFFER_COMPLETE;
            if (complete) gl.readPixels(0, 0, ...video.size, RGBA, UNSIGNED_BYTE, HEAPU8, pixels);
            gl.bindFramebuffer(FRAMEBUFFER, before);
            gl.deleteFramebuffer(target);
            return complete;
        },

        forget(video) {
            const { texture } = video;
            video.texture = 0;
            if (!texture) return;
            // After the frame that may be on its way, whose drawing names it.
            setTimeout(() => {
                GL.currentContext?.GLctx.deleteTexture(GL.textures[texture]); // none: the app has quit
                GL.textures[texture] = null;
            });
        },
    },
    // The screen kept on while a video is watched: the page's wake lock, which the browser takes back when nobody sees
    // the page, and may refuse (a low battery). Without the API, nothing.
    $imluiAwake: {
        wanted: false,
        lock: null,
        asking: false,

        async follow() {
            if (!imluiAwake.wanted) {
                imluiAwake.lock?.release();
                imluiAwake.lock = null;
                return;
            }
            if (imluiAwake.lock || imluiAwake.asking || document.hidden || !navigator.wakeLock) return;
            imluiAwake.asking = true;
            const lock = await navigator.wakeLock.request('screen').catch(() => null);
            imluiAwake.asking = false;
            lock?.addEventListener('release', () => {
                if (imluiAwake.lock === lock) imluiAwake.lock = null;
            });
            imluiAwake.lock = lock;
            if (!imluiAwake.wanted) imluiAwake.follow();
        },
    },
    $imluiAwake__postset: "document.addEventListener('visibilitychange', () => imluiAwake.follow());",

    imlui_web_video_awake__deps: ['$imluiAwake'],
    imlui_web_video_awake: (on) => {
        imluiAwake.wanted = !!on;
        imluiAwake.follow();
    },

    $imluiVideo__deps: ['$GL', 'imlui_web_video_changed'],

    imlui_web_video_open__deps: ['$imluiVideo', '$UTF8ToString', '$FS'],
    imlui_web_video_open: (kind, sourceText, bytes, size) => {
        const source = UTF8ToString(sourceText);
        if (kind === 1) return imluiVideo.open(source);
        let content = new Uint8Array();
        let error = '';
        try {
            // A file: in memory (one the user picked or dropped: imluiFiles).
            content = kind === 0 ? FS.readFile(source) : HEAPU8.subarray(bytes, bytes + size);
        } catch {
            error = 'there is no such file, or it can\'t be read';
        }
        const number = imluiVideo.open(new Blob([content], { type: imluiVideo.mediaType(content) }));
        imluiVideo.all[number].error = error;
        return number;
    },

    imlui_web_video_close__deps: ['$imluiVideo'],
    imlui_web_video_close: (number) => {
        const video = imluiVideo.all[number];
        const { element, frame, blob, gone } = video;
        delete imluiVideo.all[number];
        gone.abort();
        element.cancelVideoFrameCallback?.(frame);
        element.pause();
        element.removeAttribute('src');
        element.load(); // lets the decoder and the connection go now, not when the element is collected
        if (blob) URL.revokeObjectURL(blob);
        imluiVideo.forget(video);
    },

    imlui_web_video_play__deps: ['$imluiVideo'],
    imlui_web_video_play: (number, on) => {
        const video = imluiVideo.all[number];
        video.wants = !!on;
        video.held = video.ended = video.stopped = false;
        if (on) imluiVideo.play(video);
        else video.element.pause();
    },

    imlui_web_video_seek__deps: ['$imluiVideo'],
    imlui_web_video_seek: (number, seconds) => {
        const video = imluiVideo.all[number];
        if (!video.opened) video.start = seconds;
        else if (!imluiVideo.seek(video, seconds)) return;
        if (!video.ended) return;
        // The app hasn't heard of the end yet: for it the video plays on, from there.
        video.ended = false;
        video.wants = true;
        imluiVideo.play(video);
    },

    imlui_web_video_loop__deps: ['$imluiVideo'],
    imlui_web_video_loop: (number, on) => { imluiVideo.all[number].element.loop = !!on; },

    imlui_web_video_volume__deps: ['$imluiVideo'],
    imlui_web_video_volume: (number, volume) => {
        const { element } = imluiVideo.all[number];
        element.volume = volume; // not on an iPhone, whose volume is its user's
        element.muted = volume === 0; // a page may play this without a click
    },

    imlui_web_video_rate__deps: ['$imluiVideo'],
    imlui_web_video_rate: (number, rate) => {
        const { element } = imluiVideo.all[number];
        element.preservesPitch = true; // as it is unless a browser thinks otherwise
        element.defaultPlaybackRate = element.playbackRate = rate; // loading takes the first
    },

    imlui_web_video_seen__deps: ['$imluiVideo'],
    imlui_web_video_seen: (number, on) => { imluiVideo.all[number].seen = !!on; },

    imlui_web_video_state__deps: ['$imluiVideo'],
    imlui_web_video_state: (number, numbers) => {
        const video = imluiVideo.all[number];
        const { element } = video;
        const { currentTime, duration, videoWidth, videoHeight, readyState } = element;
        // The length of a stream without an end isn't one, nor of what isn't there yet.
        const length = Number.isFinite(duration) ? duration : 0;
        const track = [...element.audioTracks ?? []].findIndex(({ enabled }) => enabled); // Chrome has it behind a flag
        HEAPF64.set([currentTime, length, videoWidth, videoHeight, imluiVideo.loaded(video), track], numbers / 8);
        const state = [
            video.opened,
            video.opened && video.wants && readyState < 3, // HAVE_FUTURE_DATA
            video.ended,
            video.stopped,
            video.refused,
            video.error,
            element.requestVideoFrameCallback,
            video.seekRefused,
            imluiVideo.seekable(video),
        ].reduce((bits, is, i) => bits | (is ? 1 << i : 0), 0);
        video.ended = video.stopped = video.seekRefused = false;
        return state;
    },

    imlui_web_video_tracks__deps: ['$imluiVideo', '$stringToNewUTF8'],
    imlui_web_video_tracks: (number) => stringToNewUTF8([...imluiVideo.all[number].element.audioTracks ?? []]
        .map(({ language, label }) => `${language}\n${label.replaceAll('\n', ' ')}\n`).join('')),

    imlui_web_video_choose_track__deps: ['$imluiVideo'],
    imlui_web_video_choose_track: (number, index) => {
        const tracks = [...imluiVideo.all[number].element.audioTracks];
        tracks.forEach((track, i) => { if (i !== index) track.enabled = false; }); // first: one is heard at a time
        tracks[index].enabled = true;
    },

    imlui_web_video_error__deps: ['$imluiVideo', '$stringToNewUTF8'],
    imlui_web_video_error: (number) => stringToNewUTF8(imluiVideo.all[number].error),

    imlui_web_video_picture__deps: ['$imluiVideo'],
    imlui_web_video_picture: (number, maxSize) => imluiVideo.picture(imluiVideo.all[number], maxSize),

    imlui_web_video_picture_size__deps: ['$imluiVideo'],
    imlui_web_video_picture_size: (number, size) => {
        const video = imluiVideo.all[number];
        HEAP32.set(video.texture ? video.size : [0, 0], size / 4);
    },

    imlui_web_video_picture_read__deps: ['$imluiVideo'],
    imlui_web_video_picture_read: (number, pixels) => imluiVideo.read(imluiVideo.all[number], pixels),
});
