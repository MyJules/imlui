// The recording feature's JavaScript side (src/imlui/features/recording/CMakeLists.txt: --js-library on the feature's
// part for a window, so only a page whose program links the feature has it): MediaRecorder writes a camera's stream
// (camera.lib.js) with a microphone's (audio's streams.lib.js), and what comes of it is downloaded. The C++ side:
// backends/gui.cppm in this folder's parent.
addToLibrary({
    $imluiRecording: {
        all: {}, // those that go on, or whose file isn't finished, by the number C++ knows each by
        count: 0,

        // What this browser writes, the best first: H.264 and AAC in an MP4, which plays everywhere; else a WebM.
        // Without a profile H.264 is the plain one, which every encoder has. Undefined: nothing of it.
        type: (sound) => [['mp4', 'avc1', 'mp4a.40.2'], ['webm', 'vp9', 'opus'], ['webm', 'vp8', 'opus']]
            .map(([container, picture, heard]) =>
                `video/${container};codecs="${sound ? `${picture},${heard}` : picture}"`)
            .find((type) => MediaRecorder.isTypeSupported(type)),

        start(camera, sound, name, { drawn, mirrored, zoom }, bits) {
            const { element, stream } = imluiCamera.all[camera];
            const recording = {
                number: ++imluiRecording.count,
                element,
                width: element.videoWidth, // the file's, where a player doesn't find it in time
                height: element.videoHeight,
                name,
                mirrored,
                zoom,
                gone: new AbortController(), // nothing more goes into it; takes the listeners with it
                cancelled: false,
                recorder: null,
                began: 0,    // when start() was called
                going: false, // the first of it is recorded
                lasted: 0,
            };
            const { number, gone: { signal } } = recording;
            imluiRecording.all[number] = recording;
            element.addEventListener('resize', () => _imlui_web_recording_resized(number), { signal });
            const picture = drawn ? imluiRecording.drawn(recording) : stream;
            imluiRecording.run(recording, [...picture.getVideoTracks(),
                                           ...(sound ? imluiSoundStreams[sound].getAudioTracks() : [])], bits)
                .catch((error) => {
                    if (!recording.cancelled) _imlui_web_recording_failed(number, stringToNewUTF8(error.message));
                })
                .finally(() => {
                    recording.gone.abort();
                    if (drawn) picture.getTracks().forEach((track) => track.stop());
                    delete imluiRecording.all[number];
                });
            return number;
        },

        // MediaRecorder writes what the lens sees. Swapped left and right, or its middle alone (zoomed), it is a
        // canvas's stream, which gets each of the camera's pictures as it comes.
        drawn(recording) {
            const { element, mirrored, gone: { signal } } = recording;
            const canvas = document.createElement('canvas');
            canvas.width = element.videoWidth & ~1; // H.264 has even sides
            canvas.height = element.videoHeight & ~1;
            const context = canvas.getContext('2d', { alpha: false });
            if (mirrored) context.setTransform(-1, 0, 0, 1, canvas.width, 0);
            const draw = () => {
                if (signal.aborted) return;
                const { videoWidth: width, videoHeight: height } = element, part = 1 / recording.zoom;
                context.drawImage(element, width * (1 - part) / 2, height * (1 - part) / 2, width * part, height * part,
                                  0, 0, canvas.width, canvas.height);
                if (element.requestVideoFrameCallback) element.requestVideoFrameCallback(draw);
                else setTimeout(draw, 1000 / 30);
            };
            draw();
            return canvas.captureStream();
        },

        async run(recording, tracks, { video, sound }) {
            const { gone: { signal }, name } = recording;
            const recorder = recording.recorder = new MediaRecorder(new MediaStream(tracks), {
                mimeType: imluiRecording.type(tracks.length > 1), videoBitsPerSecond: video, audioBitsPerSecond: sound,
            });
            // In pieces, which a browser keeps outside the page's memory, on its disk when they are many.
            const pieces = [];
            let problem = null;
            recorder.ondataavailable = ({ data }) => pieces.push(data);
            recorder.onstart = () => { recording.going = true; };
            const stopped = new Promise((resolve) => {
                recorder.onstop = resolve;
                // What was recorded until then still comes, and then it stops.
                recorder.onerror = ({ error }) => {
                    problem = error ?? new Error('the browser can\'t record it');
                    if (recording.cancelled) return resolve();
                    _imlui_web_recording_broke(recording.number, stringToNewUTF8(problem.message));
                    imluiRecording.end(recording);
                    setTimeout(resolve, 1000);
                };
            });
            recording.began = performance.now();
            recorder.start(1000);
            await stopped;
            recording.lasted ||= imluiRecording.time(recording);
            // It stops by itself when the camera's track ends, a moment before the app knows why.
            for (let i = 0; i < 20 && !signal.aborted; ++i)
                await new Promise((resolve) => setTimeout(resolve, 50));
            if (recording.cancelled) return;

            const [type] = recorder.mimeType.split(';');
            const file = new Blob(pieces, { type });
            if (!file.size) throw problem ?? new Error('');
            // A browser that had no room for a piece says so when it is read.
            await file.slice(-1).arrayBuffer().catch(() => { throw new Error('the browser has no room for it'); });
            const format = type.split('/')[1];
            const link = document.createElement('a');
            link.href = URL.createObjectURL(file);
            link.download = format === 'mp4' ? name : name.replace(/\.[^.]*$/, `.${format}`);
            const { duration, width, height } = await imluiRecording.look(link.href);
            setTimeout(() => URL.revokeObjectURL(link.href), 60000); // the download starts after click() returned
            if (recording.cancelled) return;
            if (problem && !width) throw problem; // no player shows anything of it
            link.click();
            _imlui_web_recording_finished(recording.number, stringToNewUTF8(link.download), stringToNewUTF8(format),
                // Not in the file where it was written in pieces as a WebM.
                Number.isFinite(duration) ? duration : recording.lasted, file.size,
                width || recording.width, height || recording.height);
        },

        // What a player finds in the file.
        look: (url) => new Promise((resolve) => {
            const player = document.createElement('video');
            const tell = () => {
                resolve({ duration: player.duration, width: player.videoWidth, height: player.videoHeight });
                player.removeAttribute('src');
                player.load(); // lets go of the file
            };
            const late = setTimeout(tell, 2000);
            player.onloadedmetadata = player.onerror = () => {
                clearTimeout(late);
                player.onerror = null;
                tell();
            };
            player.muted = true;
            player.preload = 'metadata';
            player.src = url;
        }),

        // Seconds in it so far.
        time: ({ going, began }) => going ? (performance.now() - began) / 1000 : 0,

        end(recording) {
            if (!recording || recording.gone.signal.aborted) return;
            recording.lasted = imluiRecording.time(recording);
            if (recording.recorder?.state !== 'inactive') recording.recorder?.stop();
            recording.gone.abort();
        },
    },
    $imluiRecording__deps: ['$imluiCamera', '$imluiSoundStreams', '$stringToNewUTF8', 'imlui_web_recording_resized',
        'imlui_web_recording_broke', 'imlui_web_recording_finished', 'imlui_web_recording_failed'],

    imlui_web_recording_unsupported__deps: ['$imluiRecording', '$stringToNewUTF8'],
    imlui_web_recording_unsupported: () => stringToNewUTF8(
        window.MediaRecorder && imluiRecording.type(true) ? '' : 'this browser records no video'),

    imlui_web_recording_start__deps: ['$imluiRecording', '$UTF8ToString'],
    imlui_web_recording_start: (camera, sound, name, drawn, mirrored, zoom, video, heard) =>
        imluiRecording.start(camera, sound, UTF8ToString(name), { drawn, mirrored, zoom }, { video, sound: heard }),

    imlui_web_recording_zoom__deps: ['$imluiRecording'],
    imlui_web_recording_zoom: (number, zoom) => {
        const recording = imluiRecording.all[number];
        if (recording) recording.zoom = zoom;
    },

    imlui_web_recording_end__deps: ['$imluiRecording'],
    imlui_web_recording_end: (number) => imluiRecording.end(imluiRecording.all[number]),

    imlui_web_recording_cancel__deps: ['$imluiRecording'],
    imlui_web_recording_cancel: (number) => {
        const recording = imluiRecording.all[number];
        if (!recording) return;
        recording.cancelled = true;
        imluiRecording.end(recording);
    },

    imlui_web_recording_time__deps: ['$imluiRecording'],
    imlui_web_recording_time: (number) => {
        const recording = imluiRecording.all[number];
        return recording ? imluiRecording.time(recording) : 0;
    },
});
