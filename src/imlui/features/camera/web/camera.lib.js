// The camera feature's JavaScript side (src/imlui/features/camera/CMakeLists.txt: --js-library on the feature's target,
// so only a page whose program links the feature has it): the browser's cameras, each that is on playing in a <video>
// element nobody sees, whose pictures the video feature's code puts into textures of the app's WebGL context
// (video.lib.js, imluiVideo.picture). The C++ declarations: backends/gui/web.cpp in this folder's parent.
addToLibrary({
    $imluiCamera: {
        all: {},        // the cameras that are on, or about to be, by the number C++ knows each by
        count: 0,
        devices: [],    // as C++ was told last
        permission: '', // the browser's word for the page: 'prompt', 'granted', 'denied'; '' where it doesn't say
        listing: 0,     // the last listing begun
        watch: null,    // an AbortController: takes the listeners with it

        // Tells the app that there is something to look at: it renders a frame.
        changed: () => _imlui_web_camera_changed(),

        async found() { return await navigator.mediaDevices.enumerateDevices().catch(() => []); },

        // The cameras as C++ lists them. Before its user has allowed one a browser tells no more than that there is one,
        // without an id: it gets the id 'default', which is good for the first one afterwards too.
        described(found) {
            return found.filter(({ kind }) => kind === 'videoinput').map((device, i) => {
                const label = device.label.replaceAll('\n', ' ');
                // Firefox has no capabilities here; on a phone it says it in the name, as Chrome does.
                const [mode] = device.getCapabilities?.().facingMode ?? [];
                const [, named] = /\bfacing (front|back)\b/i.exec(label) ?? [];
                return {
                    id: device.deviceId || 'default',
                    // Without the USB numbers Chrome puts after it.
                    name: label.replace(/ \([\da-f]{4}:[\da-f]{4}\)$/i, '') || `Camera ${i + 1}`,
                    facing: { user: 'front', environment: 'back' }[mode] ?? named?.toLowerCase() ?? '',
                };
            }).filter(({ id }, i, all) => all.findIndex((other) => other.id === id) === i);
        },

        // Lists the cameras again. Not while one is being opened: allowed, it has another id than the one it was opened
        // with, and C++ gets that together with the list that has it.
        async list() {
            const turn = ++imluiCamera.listing;
            const found = await imluiCamera.found();
            const cameras = Object.values(imluiCamera.all);
            if (turn !== imluiCamera.listing || !imluiCamera.watch || cameras.some(({ waits }) => waits)) return;
            imluiCamera.devices = imluiCamera.described(found);
            for (const camera of cameras) camera.id = camera.device;
            _imlui_web_camera_listed();
        },

        async look() {
            imluiCamera.watch = new AbortController();
            const { signal } = imluiCamera.watch;
            navigator.mediaDevices.addEventListener('devicechange', imluiCamera.list, { signal });
            // No frame comes while nobody sees the page, so nothing else would turn a camera off.
            const seen = () => _imlui_web_camera_seen(!document.hidden);
            document.addEventListener('visibilitychange', seen, { signal });
            seen();
            const status = await navigator.permissions?.query({ name: 'camera' }).catch(() => null);
            if (signal.aborted) return;
            const follow = () => { imluiCamera.permission = status?.state ?? ''; };
            follow();
            // Allowed or not in the browser's settings: another list, which has a Camera try again.
            status?.addEventListener('change', () => {
                follow();
                imluiCamera.list();
            }, { signal });
            imluiCamera.list();
        },

        open(id, facing, width, height, frameRate) {
            const element = document.createElement('video');
            const camera = {
                element,
                gone: new AbortController(), // takes the listeners with it
                waits: true,    // for the browser, and its user
                asks: imluiCamera.permission !== 'granted',
                shows: false,   // it gave a picture
                stream: null,
                device: '',     // the one it turned out to be
                id: '',         // the same, once the list has it
                frameRate: 0,
                can: { minZoom: 1, maxZoom: 1, minExposure: 0, maxExposure: 0 }, // able()'s
                wished: null,   // steer()'s, until the browser was told
                steering: false,
                litAt: Infinity, // when it got used to its light
                problem: 0,     // Problem's, and why: `error`
                error: '',
                fresh: false,   // for imluiVideo.picture(), as the next three
                shown: -1,
                texture: 0,
                size: [0, 0],
                small: null,    // a canvas's context, for a listener's pictures
            };
            const number = ++imluiCamera.count;
            imluiCamera.all[number] = camera;
            if (imluiCamera.permission === 'denied') {
                camera.waits = false;
                imluiCamera.fail(camera, { name: 'NotAllowedError', message: 'blocked in its settings' });
                return number;
            }
            // The camera is the app's choice, the rest are wishes: "ideal" never keeps one from opening. Which way it
            // looks is asked for where the list doesn't know the cameras yet.
            const wished = { width: { ideal: width }, height: { ideal: height }, frameRate: { ideal: frameRate } };
            if (id !== 'default') wished.deviceId = { exact: id };
            else if (facing) wished.facingMode = { ideal: facing };
            imluiCamera.start(camera, wished);
            return number;
        },

        async start(camera, wished) {
            const { element, gone } = camera;
            let stream = null;
            let problem = null;
            try {
                stream = await navigator.mediaDevices.getUserMedia({ video: wished });
            } catch (error) {
                problem = error;
            }
            camera.waits = false;
            if (gone.signal.aborted) { // it wasn't waited for; the question's answer counts for the list
                stream?.getTracks().forEach((track) => track.stop());
                imluiCamera.list();
                return;
            }
            if (problem) {
                await imluiCamera.list(); // before it is told: a new list has it tried again
                imluiCamera.fail(camera, problem);
                return;
            }
            const { signal } = gone;
            const [track] = stream.getVideoTracks();
            const settings = track.getSettings();
            camera.stream = stream;
            camera.asks = false;
            camera.device = settings.deviceId ?? '';
            camera.frameRate = settings.frameRate ?? 0;
            camera.can = imluiCamera.able(track);
            track.addEventListener('ended', () => imluiCamera.ended(camera), { signal });
            const picture = () => {
                camera.fresh = camera.shows = true;
                imluiCamera.changed();
            };
            element.addEventListener('loadeddata', picture, { signal });
            element.addEventListener('resize', imluiCamera.changed, { signal }); // a phone that was turned
            document.addEventListener('webglcontextlost', () => { // the texture is gone with it
                imluiVideo.forget(camera);
                camera.fresh = true;
            }, { signal, capture: true });
            if (element.requestVideoFrameCallback) {
                const next = () => { camera.frame = element.requestVideoFrameCallback(() => { picture(); next(); }); };
                next();
            }
            element.muted = true; // so it may play without a click
            element.playsInline = true;
            element.srcObject = stream;
            element.play().catch(() => {}); // turned off before it did
            imluiCamera.changed();
            imluiCamera.list();
        },

        // What the track can do: Chrome on a phone has most of it, on a desktop next to nothing, Firefox nothing.
        able(track) {
            const { zoom, torch, focusMode = [], exposureMode = [], exposureCompensation: exposure } =
                track.getCapabilities?.() ?? {};
            const unit = zoom?.min >= 1 ? zoom.min : 1; // some webcams count from 100
            const points = !!navigator.mediaDevices.getSupportedConstraints().pointsOfInterest;
            const focus = points && focusMode.includes('single-shot') && focusMode.includes('continuous');
            const exposes = exposure?.min <= 0 && exposure.max >= 0;
            return {
                unit,
                minZoom: zoom?.max > zoom?.min ? zoom.min / unit : 1,
                maxZoom: zoom?.max > zoom?.min ? zoom.max / unit : 1,
                light: !!torch,
                focus,
                // Chrome doesn't say whether a point counts for the light. On a phone it sets that with the focus's, and
                // only a phone's camera knows where it looks.
                meter: focus || (points && exposureMode.includes('continuous') && !!track.getSettings().facingMode),
                minExposure: exposes ? exposure.min : 0,
                maxExposure: exposes ? exposure.max : 0,
            };
        },

        // Tells the browser what is wished of the track, the last of it alone while it is busy with one before. It is one
        // set of all, as each call takes the place of the one before.
        async steer(camera, wished) {
            const { gone, can, stream } = camera;
            camera.wished = wished;
            if (!wished.light) camera.litAt = Infinity;
            if (camera.steering) return;
            camera.steering = true;
            while (camera.wished && !gone.signal.aborted) {
                const { zoom, light, exposure, focusing, x, y } = camera.wished;
                camera.wished = null;
                await stream.getVideoTracks()[0].applyConstraints({ advanced: [{
                    ...can.maxZoom > 1 && { zoom: zoom * can.unit },
                    ...can.light && { torch: light },
                    ...can.maxExposure > can.minExposure && { exposureCompensation: exposure },
                    ...can.focus && { focusMode: focusing ? 'single-shot' : 'continuous' },
                    ...can.meter && { pointsOfInterest: focusing ? [{ x, y }] : [] },
                }] }).catch(({ message }) => console.warn(`imlui: camera: ${message}`));
                // Nothing says when the picture is right again.
                if (light && !Number.isFinite(camera.litAt)) camera.litAt = performance.now() + 1000;
            }
            camera.steering = false;
        },

        // The browser ended it: unplugged, or not allowed any more, which only the list and the permission tell apart.
        async ended(camera) {
            const found = await imluiCamera.found();
            const status = await navigator.permissions?.query({ name: 'camera' }).catch(() => null);
            const there = found.some(({ kind, deviceId }) =>
                kind === 'videoinput' && (!deviceId || deviceId === camera.device));
            const taken = there && status && status.state !== 'granted';
            imluiCamera.fail(camera, taken ? { name: 'NotAllowedError', message: 'taken back' } : { name: 'ended' });
        },

        fail(camera, { name, message }) {
            if (camera.gone.signal.aborted || camera.problem) return;
            const failed = [1, 'the camera failed'];
            const denied = [4, 'the browser doesn\'t allow the camera'];
            const [problem, why] = {
                NotAllowedError: denied,
                SecurityError: denied,
                NotReadableError: [2, 'another app uses the camera, or it can\'t be read'],
                NotFoundError: [3, 'there is no camera'],
                OverconstrainedError: [3, 'the camera isn\'t there any more'], // its id is all that must fit
                ended: [3, 'the camera was unplugged'],
            }[name] ?? failed;
            camera.problem = problem;
            camera.error = why + (message ? ` (${message})` : '');
            imluiCamera.changed();
        },
    },
    $imluiCamera__deps: ['$imluiVideo', 'imlui_web_camera_changed', 'imlui_web_camera_listed', 'imlui_web_camera_seen'],

    imlui_web_camera_unsupported__deps: ['$stringToNewUTF8'],
    imlui_web_camera_unsupported: () => stringToNewUTF8(
        navigator.mediaDevices?.getUserMedia ? ''
        : window.isSecureContext ? 'this browser has no cameras for a page'
        : 'a browser gives a page the camera only over https, or from localhost'),

    imlui_web_camera_watch__deps: ['$imluiCamera'],
    imlui_web_camera_watch: () => { imluiCamera.look(); },

    imlui_web_camera_unwatch__deps: ['$imluiCamera'],
    imlui_web_camera_unwatch: () => {
        imluiCamera.watch?.abort();
        imluiCamera.watch = null;
    },

    imlui_web_camera_list__deps: ['$imluiCamera', '$stringToNewUTF8'],
    imlui_web_camera_list: () => stringToNewUTF8(
        imluiCamera.devices.map(({ id, name, facing }) => `${id}\n${name}\n${facing}\n`).join('')),

    imlui_web_camera_open__deps: ['$imluiCamera', '$UTF8ToString'],
    imlui_web_camera_open: (id, facing, width, height, frameRate) =>
        imluiCamera.open(UTF8ToString(id), UTF8ToString(facing), width, height, frameRate),

    imlui_web_camera_close__deps: ['$imluiCamera'],
    imlui_web_camera_close: (number) => {
        const camera = imluiCamera.all[number];
        const { element, frame, stream, gone } = camera;
        delete imluiCamera.all[number];
        gone.abort();
        stream?.getTracks().forEach((track) => track.stop()); // its light goes off
        element.cancelVideoFrameCallback?.(frame);
        element.srcObject = null;
        imluiVideo.forget(camera);
    },

    imlui_web_camera_state__deps: ['$imluiCamera'],
    imlui_web_camera_state: (number, numbers) => {
        const { element, asks, shows, id, frameRate, problem, can, litAt } = imluiCamera.all[number];
        HEAPF64.set([element.videoWidth, element.videoHeight, frameRate, problem, id ? 1 : 0, can.minZoom, can.maxZoom,
                     can.light ? 1 : 0, can.focus ? 1 : 0, performance.now() >= litAt ? 1 : 0,
                     can.meter ? 1 : 0, can.minExposure, can.maxExposure], numbers / 8);
        return problem ? 3 : shows ? 2 : asks ? 0 : 1; // Stream::Status's
    },

    imlui_web_camera_control__deps: ['$imluiCamera'],
    imlui_web_camera_control: (number, zoom, light, exposure, focusing, x, y) => {
        imluiCamera.steer(imluiCamera.all[number], { zoom, light: !!light, exposure, focusing, x, y });
    },

    imlui_web_camera_device__deps: ['$imluiCamera', '$stringToNewUTF8'],
    imlui_web_camera_device: (number) => stringToNewUTF8(imluiCamera.all[number].id),

    imlui_web_camera_error__deps: ['$imluiCamera', '$stringToNewUTF8'],
    imlui_web_camera_error: (number) => stringToNewUTF8(imluiCamera.all[number].error),

    imlui_web_camera_tells_pictures__deps: ['$imluiCamera'],
    imlui_web_camera_tells_pictures: (number) => !!imluiCamera.all[number].element.requestVideoFrameCallback,

    imlui_web_camera_picture__deps: ['$imluiCamera'],
    imlui_web_camera_picture: (number, maxSize) => imluiVideo.picture(imluiCamera.all[number], maxSize),

    imlui_web_camera_picture_size__deps: ['$imluiCamera'],
    imlui_web_camera_picture_size: (number, size) => {
        const camera = imluiCamera.all[number];
        HEAP32.set(camera.texture ? camera.size : [0, 0], size / 4);
    },

    imlui_web_camera_picture_read__deps: ['$imluiCamera'],
    imlui_web_camera_picture_read: (number, pixels) => imluiVideo.read(imluiCamera.all[number], pixels),

    imlui_web_camera_picture_time__deps: ['$imluiCamera'],
    imlui_web_camera_picture_time: (number) => imluiCamera.all[number].element.currentTime,

    imlui_web_camera_picture_small__deps: ['$imluiCamera'],
    imlui_web_camera_picture_small: (number, width, height, pixels) => {
        const camera = imluiCamera.all[number];
        try {
            // In the browser's memory, not the GPU's: it is made to be read.
            camera.small ??= new OffscreenCanvas(width, height).getContext('2d', { willReadFrequently: true });
            const { canvas } = camera.small;
            if (canvas.width !== width || canvas.height !== height) Object.assign(canvas, { width, height });
            camera.small.imageSmoothingQuality = 'medium'; // each pixel of all it stands for
            camera.small.drawImage(camera.element, 0, 0, width, height);
            HEAPU8.set(camera.small.getImageData(0, 0, width, height).data, pixels);
            return true;
        } catch { // no such canvas (an old browser), or no memory for it
            return false;
        }
    },
});
