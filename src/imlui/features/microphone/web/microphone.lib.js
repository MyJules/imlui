// The microphone feature's JavaScript side (src/imlui/features/microphone/CMakeLists.txt: --js-library on the feature's
// target for a window, so only a page whose program links the feature has it): the browser's microphones. Each that is
// on has an AudioContext of its own, whose worklet hands the samples to the page, 512 frames a message, and plays
// silence. The C++ side: backends/gui/web.cpp in this folder's parent.
addToLibrary({
    $imluiMicrophone: {
        all: {},        // the microphones that are on, or about to be, by the number C++ knows each by
        count: 0,
        devices: [],    // as C++ was told last
        permission: '', // the browser's word for the page: 'prompt', 'granted', 'denied'; '' where it doesn't say
        listing: 0,     // the last listing begun
        watch: null,    // an AbortController: takes the listeners with it

        // Runs in the browser's audio thread, as a module of its own. It never writes its output: silence.
        worklet: `registerProcessor('imlui-microphone', class extends AudioWorkletProcessor {
            constructor({ processorOptions: { channels } }) {
                super();
                this.channels = channels;
                this.begin();
                this.port.onmessage = () => { this.off = true; };
            }
            begin() {
                this.block = new Float32Array(512 * this.channels);
                this.at = 0;
            }
            process([input]) {
                for (let i = 0; i < (input[0]?.length ?? 0); ++i) {
                    for (let c = 0; c < this.channels; ++c) this.block[this.at++] = input[c]?.[i] ?? 0;
                    if (this.at < this.block.length) continue;
                    this.port.postMessage(this.block, [this.block.buffer]);
                    this.begin();
                }
                return !this.off;
            }
        });`,

        async found() { return await navigator.mediaDevices.enumerateDevices().catch(() => []); },

        // The microphones as C++ lists them. Before its user has allowed one a browser tells no more than that there is
        // one, without an id: it gets the id 'default', which is good for the default one afterwards too.
        described(found) {
            const inputs = found.filter(({ kind }) => kind === 'audioinput');
            // Chrome lists the default one a second time as 'default', and on Windows the one for calls as
            // 'communications'. Elsewhere the default one is the first.
            const standard = inputs.find(({ deviceId }) => deviceId === 'default');
            const real = inputs.filter(({ deviceId }) => deviceId !== 'default' && deviceId !== 'communications');
            const same = standard ? real.filter(({ groupId }) => groupId && groupId === standard.groupId) : real;
            const chosen = same.find(({ label }) => standard?.label.endsWith(label)) ?? same[0];
            const shown = standard && !chosen ? [standard, ...real] : real;
            return shown.map((device, i) => ({
                id: device.deviceId || 'default',
                // Without the USB numbers Chrome puts after it.
                name: device.label.replaceAll('\n', ' ').replace(/ \([\da-f]{4}:[\da-f]{4}\)$/i, '')
                    || `Microphone ${i + 1}`,
                standard: device === (chosen ?? standard),
            })).filter(({ id }, i, all) => all.findIndex((other) => other.id === id) === i);
        },

        // Lists the microphones again. Not while one is being opened: allowed, it has another id than the one it was
        // opened with, and C++ gets that together with the list that has it.
        async list() {
            const turn = ++imluiMicrophone.listing;
            const found = await imluiMicrophone.found();
            const microphones = Object.values(imluiMicrophone.all);
            if (turn !== imluiMicrophone.listing || microphones.some(({ waits }) => waits)) return;
            imluiMicrophone.devices = imluiMicrophone.described(found);
            for (const microphone of microphones) {
                microphone.begin?.();
                microphone.begin = null;
            }
            if (imluiMicrophone.watch) _imlui_web_microphone_listed();
        },

        async look() {
            imluiMicrophone.watch = new AbortController();
            const { signal } = imluiMicrophone.watch;
            navigator.mediaDevices.addEventListener('devicechange', imluiMicrophone.list, { signal });
            // No frame comes while nobody sees the page, so nothing else would turn a microphone off.
            const seen = () => _imlui_web_microphone_seen(!document.hidden);
            document.addEventListener('visibilitychange', seen, { signal });
            seen();
            const status = await navigator.permissions?.query({ name: 'microphone' }).catch(() => null);
            if (signal.aborted) return;
            const follow = () => { imluiMicrophone.permission = status?.state ?? ''; };
            follow();
            // Allowed or not in the browser's settings: another list, which has a Microphone try again.
            status?.addEventListener('change', () => {
                follow();
                imluiMicrophone.list();
            }, { signal });
            imluiMicrophone.list();
        },

        open(id) {
            const microphone = {
                number: ++imluiMicrophone.count,
                gone: new AbortController(), // takes the listeners with it
                waits: true,  // for the browser, and its user
                asks: imluiMicrophone.permission !== 'granted' && imluiMicrophone.permission !== 'denied',
                failed: false,
                begin: null,  // once the list has it
                stream: null,
                device: '',   // the one it turned out to be
                context: null,
                node: null,
            };
            imluiMicrophone.all[microphone.number] = microphone;
            imluiMicrophone.start(microphone, id);
            return microphone.number;
        },

        async start(microphone, id) {
            const { gone: { signal } } = microphone;
            // The sound as it is, not as a call wants it.
            const wished = { echoCancellation: false, noiseSuppression: false, autoGainControl: false };
            if (id !== 'default') wished.deviceId = { exact: id };
            let problem = null;
            try {
                if (imluiMicrophone.permission === 'denied')
                    throw { name: 'NotAllowedError', message: 'blocked in its settings' };
                microphone.stream = await navigator.mediaDevices.getUserMedia({ audio: wished });
                if (!signal.aborted) await imluiMicrophone.connect(microphone);
            } catch (error) {
                problem = error;
            }
            microphone.waits = false;
            if (signal.aborted) { // it wasn't waited for; the question's answer counts for the list
                imluiMicrophone.stop(microphone);
                imluiMicrophone.list();
                return;
            }
            await imluiMicrophone.list(); // before a failure is told: a new list has it tried again
            if (problem) imluiMicrophone.fail(microphone, problem);
        },

        async connect(microphone) {
            const { number, stream, gone: { signal } } = microphone;
            const [track] = stream.getAudioTracks();
            imluiSoundStreams[number] = stream; // for who records it
            const settings = track.getSettings();
            const channels = Math.min(settings.channelCount || 1, 2);
            microphone.device = settings.deviceId ?? '';
            track.addEventListener('ended', () => imluiMicrophone.ended(microphone), { signal });
            const context = microphone.context = new AudioContext();
            const module = URL.createObjectURL(new Blob([imluiMicrophone.worklet], { type: 'text/javascript' }));
            try {
                await context.audioWorklet.addModule(module);
            } finally {
                URL.revokeObjectURL(module);
            }
            if (signal.aborted) return;
            const node = microphone.node = new AudioWorkletNode(context, 'imlui-microphone', {
                channelCount: channels, channelCountMode: 'explicit', processorOptions: { channels },
            });
            node.port.onmessage = ({ data }) => {
                if (signal.aborted) return;
                const samples = _malloc(data.byteLength);
                HEAPF32.set(data, samples / 4);
                _imlui_web_microphone_samples(number, samples, data.length);
                _free(samples);
            };
            // A page nobody has clicked in yet may have to wait with its sound, in and out.
            const resume = () => { if (context.state !== 'running') context.resume().catch(() => {}); };
            for (const type of ['pointerup', 'touchend', 'keydown'])
                document.addEventListener(type, resume, { signal, capture: true });
            microphone.begin = () => {
                const { devices } = imluiMicrophone;
                const { id } = devices.find((d) => d.id === microphone.device)
                    ?? (microphone.device === 'default' ? devices.find(({ standard }) => standard) : null) ?? { id: '' };
                microphone.device = id || microphone.device;
                _imlui_web_microphone_opened(number, channels, context.sampleRate, stringToNewUTF8(id));
                context.createMediaStreamSource(stream).connect(node).connect(context.destination);
            };
        },

        // Its light goes off.
        stop({ number, stream, context, node }) {
            delete imluiSoundStreams[number];
            stream?.getTracks().forEach((track) => track.stop());
            node?.port.postMessage('off');
            context?.close();
        },

        // The browser ended it: unplugged, or not allowed any more, which only the list and the permission tell apart.
        async ended(microphone) {
            const found = await imluiMicrophone.found();
            const status = await navigator.permissions?.query({ name: 'microphone' }).catch(() => null);
            const there = found.some(({ kind, deviceId }) =>
                kind === 'audioinput' && (!deviceId || deviceId === microphone.device));
            const taken = there && status && status.state !== 'granted';
            imluiMicrophone.fail(microphone,
                taken ? { name: 'NotAllowedError', message: 'taken back' } : { name: 'ended' });
        },

        fail(microphone, { name, message }) {
            if (microphone.gone.signal.aborted || microphone.failed) return;
            microphone.failed = true;
            const failed = [1, 'the microphone failed'];
            const denied = [4, 'the browser doesn\'t allow the microphone'];
            const [problem, why] = {
                NotAllowedError: denied,
                SecurityError: denied,
                NotReadableError: [2, 'another app uses the microphone, or it can\'t be read'],
                NotFoundError: [3, 'there is no microphone'],
                OverconstrainedError: [3, 'the microphone isn\'t there any more'], // its id is all that must fit
                ended: [3, 'the microphone was unplugged'],
            }[name] ?? failed;
            _imlui_web_microphone_failed(microphone.number, problem,
                stringToNewUTF8(why + (message ? ` (${message})` : '')));
        },
    },
    $imluiMicrophone__deps: ['$imluiSoundStreams', '$stringToNewUTF8', 'malloc', 'free',
        'imlui_web_microphone_opened', 'imlui_web_microphone_samples', 'imlui_web_microphone_failed', 'imlui_web_microphone_listed',
        'imlui_web_microphone_seen'],

    imlui_web_microphone_unsupported__deps: ['$stringToNewUTF8'],
    imlui_web_microphone_unsupported: () => stringToNewUTF8(
        navigator.mediaDevices?.getUserMedia && window.AudioWorkletNode ? ''
        : window.isSecureContext ? 'this browser has no microphones for a page'
        : 'a browser gives a page the microphone only over https, or from localhost'),

    imlui_web_microphone_watch__deps: ['$imluiMicrophone'],
    imlui_web_microphone_watch: () => { imluiMicrophone.look(); },

    imlui_web_microphone_unwatch__deps: ['$imluiMicrophone'],
    imlui_web_microphone_unwatch: () => {
        imluiMicrophone.watch?.abort();
        imluiMicrophone.watch = null;
    },

    imlui_web_microphone_list__deps: ['$imluiMicrophone', '$stringToNewUTF8'],
    imlui_web_microphone_list: () => stringToNewUTF8(imluiMicrophone.devices.map(({ id, name, standard }) =>
        `${id}\n${name}\n${standard ? 'default' : ''}\n`).join('')),

    imlui_web_microphone_open__deps: ['$imluiMicrophone', '$UTF8ToString'],
    imlui_web_microphone_open: (id) => imluiMicrophone.open(UTF8ToString(id)),

    imlui_web_microphone_asks__deps: ['$imluiMicrophone'],
    imlui_web_microphone_asks: (number) => imluiMicrophone.all[number].asks,

    imlui_web_microphone_close__deps: ['$imluiMicrophone'],
    imlui_web_microphone_close: (number) => {
        const microphone = imluiMicrophone.all[number];
        delete imluiMicrophone.all[number];
        microphone.gone.abort();
        if (!microphone.waits) imluiMicrophone.stop(microphone); // else once the browser has answered
    },
});
