// Camera:record() in a real browser (web.recording, tests/web/CMakeLists.txt), with the camera and the microphone Chrome
// makes up (a green picture with a clock in it, a beep twice a second): each check looks at what the app is told, and at
// the file itself, which the page keeps instead of downloading it. Nothing is heard: Chrome is muted, and the files are
// played without their sound.
//   node run.mjs <the app's folder> <the folder of the one without the microphone feature> [<recording.mp4>]
// Exits with 77 (skipped) without a Chrome.
import assert from 'node:assert/strict';
import { writeFileSync } from 'node:fs';
import { findChrome, openPage, serve, wait } from '../browser.mjs';

const [app, silentApp, recordingFile] = process.argv.slice(2);
const chrome = findChrome();
if (!chrome) {
    console.log('skipped: no Chrome (set CHROME to its program)');
    process.exit(77);
}

// What the page asks for, what it got, and what it would have downloaded. `question`: a promise the microphone's answer
// waits for; `refusal`: a name of an error, for the next microphones.
const before = `
    window.tracks = [];
    window.question = null;
    window.refusal = '';
    const { getUserMedia } = MediaDevices.prototype;
    MediaDevices.prototype.getUserMedia = async function(wished) {
        if (wished.audio) {
            await question;
            if (refusal) throw new DOMException('as the test says', refusal);
        }
        const stream = await getUserMedia.call(this, wished);
        tracks.push(...stream.getTracks());
        return stream;
    };
    window.live = (kind) => tracks.filter((track) => track.kind === kind && track.readyState === 'live').length;
    window.recorders = [];
    window.MediaRecorder = class extends MediaRecorder {
        constructor(stream, options) {
            super(stream, options);
            recorders.push({ options, recorder: this, tracks: stream.getTracks() });
        }
    };
    window.downloads = [];
    HTMLAnchorElement.prototype.click = function() {
        const { download: name } = this;
        downloads.push(fetch(this.href).then((answer) => answer.blob()).then((blob) => ({ name, blob })));
    };
    // The newest file as a player has it: its size and length, the colors of a picture (in the middle), its sound.
    window.look = async (part = 0.5) => {
        const { name, blob } = await downloads.at(-1);
        const player = document.createElement('video');
        const comes = (event) => new Promise((done, failed) => {
            player.addEventListener(event, done, { once: true });
            player.addEventListener('error', () => failed(new Error(player.error.message)), { once: true });
        });
        player.muted = true;
        player.src = URL.createObjectURL(blob);
        await comes('loadeddata');
        const inHeader = player.duration;
        if (!Number.isFinite(player.duration)) {
            player.currentTime = 1e6;
            await comes('seeked');
        }
        const duration = Number.isFinite(player.duration) ? player.duration : player.currentTime;
        player.currentTime = duration * part;
        await comes('seeked');
        const { videoWidth: width, videoHeight: height } = player;
        const context = new OffscreenCanvas(width, height).getContext('2d');
        context.drawImage(player, 0, 0);
        const { data } = context.getImageData(0, 0, width, height);
        const bright = []; // where the clock's line is, at the left unless it is mirrored, between the bright corners
        for (let y = 30; y < 64; ++y)
            for (let x = 90; x < width - 90; ++x) if (data[(y * width + x) * 4 + 1] > 200) bright.push(x);
        const clock = bright.reduce((sum, x) => sum + x, 0) / bright.length;
        // Right and left of the middle, where its circle is only when it is twice as large.
        const beside = Math.max(...[-270, 270].map((x) => data[((height / 2 + 5) * width + width / 2 + x) * 4 + 1]));
        const sound = await new OfflineAudioContext(1, 1, 48000).decodeAudioData(await blob.arrayBuffer())
            .catch(() => null);
        const peak = sound && sound.getChannelData(0).reduce((most, sample) => Math.max(most, Math.abs(sample)), 0);
        return { name, type: blob.type, bytes: blob.size, width, height, duration, headed: Number.isFinite(inHeader),
                 corner: [...data.slice(0, 3)], beside, clock, sound: sound?.duration ?? 0, peak };
    };`;

let page;
let site;
const lua = (code) => page.lua(code);
const until = (condition, ms) =>
    page.until(condition, async () => await lua(`return not not (${condition})`) === 'true', ms).catch(async (error) => {
        error.message += `\n${await lua('return c and c.status .. ", failed: " .. tostring(failed) .. ", ended: " .. ' +
                                        'tostring(r and r.ended)')}`;
        throw error;
    });
const permission = (name, setting) => page.send('Browser.setPermission',
    { origin: site.url, permission: { name }, setting });
const live = (kind) => page.run(`live('${kind}')`);
const downloads = () => page.run('downloads.length');
/** Shows `Camera { <props> }` as `c`, running. */
const show = async (props = '') => {
    await lua(`c = Camera { width = 320, ${props} } show(c)`);
    await until('c.status == "running"');
};
/** Records `seconds` of `c`, by what the element says. */
const recordFor = async (seconds, options = 'nil', name = 'C:/somewhere/clip.mp4') => {
    await lua(`record("${name}", ${options})`);
    assert.equal(await lua('return c.recording'), 'true');
    await until(`failed or c.recordedTime >= ${seconds}`, 20000);
    assert.equal(await lua('return failed'), 'nil');
};
/** What the app was told, once it is. */
const result = async () => {
    await until('r or failed');
    assert.equal(await lua('return failed'), 'nil');
    assert.equal(await lua('return tostring(c.recording) .. c.recordedTime'), 'false0');
    const [path, format, duration, size, width, height, ended, message] = (await lua(
        'return table.concat({ r.path, r.format, r.duration, r.size, r.width, r.height, r.ended, r.message }, "|")'))
        .split('|');
    return { path, format, duration: Number(duration), size: Number(size), width: Number(width),
             height: Number(height), ended, message };
};
/** The same, and that the file is as it says. */
const checkedFile = async () => {
    const told = await result();
    const file = await page.run('look()');
    assert.equal(file.name, told.path);
    assert.equal(file.type, `video/${told.format}`);
    assert.equal(file.bytes, told.size);
    assert.deepEqual([file.width, file.height], [told.width, told.height]);
    assert.ok(Math.abs(file.duration - told.duration) < 0.5, `${file.duration} s, told ${told.duration}`);
    const [r, g, b] = file.corner;
    assert.ok(g > 100 && g > r + 60 && g > b + 60, `its corner: ${file.corner}`);
    return { told, file };
};
const stopped = async () => {
    await lua('c:stopRecording()');
    assert.equal(await lua('return tostring(c.recording) .. c.recordedTime'), 'false0');
    return await checkedFile();
};
const hidden = (on) => page.run(on
    ? `Object.defineProperty(document, 'hidden', { value: true, configurable: true }),
       document.dispatchEvent(new Event('visibilitychange')), 0`
    : `delete document.hidden, document.dispatchEvent(new Event('visibilitychange')), 0`);
const endTrack = (kind) => page.run(`(() => {
    const track = tracks.findLast((track) => track.kind === '${kind}' && track.readyState === 'live');
    track.stop();
    track.dispatchEvent(new Event('ended'));
})()`);

let seen; // a file that isn't mirrored

const checks = {
    async 'without sound: an MP4 as the camera sees it, downloaded once it is stopped'() {
        await permission('camera', 'granted');
        await permission('microphone', 'granted');
        await show();
        assert.equal(await lua('return tostring(c.recording) .. c.recordedTime'), 'false0');
        await recordFor(2, '{ mirrored = false }');
        const first = Number(await lua('return c.recordedTime'));
        await wait(700);
        assert.ok(Number(await lua('return c.recordedTime')) > first, 'recordedTime stands still');
        assert.equal(await downloads(), 0);
        const { told, file } = await stopped();
        assert.equal(await downloads(), 1);
        assert.deepEqual([told.path, told.format, told.ended, told.message], ['clip.mp4', 'mp4', 'stopped', '']);
        assert.deepEqual([told.width, told.height], [1280, 720]);
        assert.ok(told.duration > first && told.duration < first + 3, `${told.duration} s after ${first}`);
        assert.equal(file.sound, 0);
        assert.ok(file.headed, 'its length isn\'t in the file');
        assert.equal(await lua('return c.status'), 'running'); // the preview goes on
        assert.equal(await live('audio'), 0);
        const { options, type } = await page.run('({ options: recorders[0].options, type: recorders[0].recorder.mimeType })');
        assert.equal(options.mimeType, 'video/mp4;codecs="avc1"');
        console.log(`        asked for ${options.mimeType}, ${options.videoBitsPerSecond} bits a second, got ${type}`);
        seen = file;
    },

    async 'with sound, as it is shown: mirrored, and the microphone off afterwards'() {
        await recordFor(2, '{ microphone = "default", quality = "high" }');
        assert.equal(await live('audio'), 1);
        const { told, file } = await stopped();
        assert.equal(told.ended, 'stopped');
        assert.ok(Math.abs(file.sound - file.duration) < 0.5, `${file.sound} s of sound, ${file.duration} s`);
        assert.ok(file.peak > 0.05, `no beep: ${file.peak}`);
        const { options } = await page.run('({ options: recorders.at(-1).options })');
        assert.equal(options.mimeType, 'video/mp4;codecs="avc1,mp4a.40.2"');
        assert.equal(options.audioBitsPerSecond, 192000);
        assert.ok(options.videoBitsPerSecond > (await page.run('recorders[0].options.videoBitsPerSecond')) * 1.9);
        await page.until('the microphone off', async () => await live('audio') === 0);
        if (recordingFile)
            writeFileSync(recordingFile, Buffer.from(await page.run(`downloads.at(-1).then(async ({ blob }) => {
                let text = '';
                for (const byte of new Uint8Array(await blob.arrayBuffer())) text += String.fromCharCode(byte);
                return btoa(text);
            })`), 'base64'));
        console.log(`        the clock at ${seen.clock.toFixed()} of ${seen.width}, mirrored at ${file.clock.toFixed()}`);
        assert.ok(seen.clock < seen.width / 3 && Math.abs(seen.clock + file.clock - seen.width) < 20);
    },

    async 'mirrored it has as many pictures as the camera gives'() {
        const count = () => page.run(`downloads.at(-1).then(async ({ blob }) => {
            const player = document.createElement('video');
            player.muted = true;
            player.src = URL.createObjectURL(blob);
            await player.play();
            await new Promise((done) => { player.onended = done; });
            return player.getVideoPlaybackQuality().totalVideoFrames / player.duration;
        })`);
        await recordFor(3, '{ mirrored = true }');
        await stopped();
        const mirrored = await count();
        await recordFor(3, '{ mirrored = false }');
        await stopped();
        const plain = await count();
        console.log(`        ${mirrored.toFixed(1)} pictures a second, not mirrored ${plain.toFixed(1)}`);
        assert.ok(mirrored > plain * 0.7);
    },

    async 'zoomed on the way it goes on, with its middle from there'() {
        for (const mirrored of [false, true]) {
            const count = await downloads();
            await recordFor(2, `{ mirrored = ${mirrored} }`);
            await lua('c.zoom = 2');
            await until('c.recordedTime >= 5');
            const { told } = await stopped();
            await lua('c.zoom = 1');
            assert.equal(await downloads(), count + 1);
            assert.deepEqual([told.ended, told.width, told.height], ['stopped', 1280, 720]);
            const early = await page.run('look(0.1)'), late = await page.run('look(0.9)');
            console.log(`        beside its circle ${early.beside}, then ${late.beside}`);
            assert.ok(early.beside < 200 && late.beside > 200);
        }
    },

    async 'the camera is on while the browser asks for the microphone, and then it begins'() {
        await page.run('question = new Promise((done) => { window.answer = done; }), 0');
        await lua('record("a.mp4", { microphone = "default" })');
        await wait(1500);
        assert.equal(await lua('return c.status .. tostring(c.recording) .. c.recordedTime'), 'runningtrue0');
        assert.equal(await live('video'), 1);
        await page.run('answer(), question = null, 0');
        await until('failed or c.recordedTime > 1');
        const { told, file } = await stopped();
        assert.ok(told.duration < 6 && file.sound > 0);
    },

    async 'without the microphone that was asked for there is no recording'() {
        const count = await downloads();
        await page.run('refusal = "NotAllowedError", 0');
        await lua('record("a.mp4", { microphone = "default" })');
        await until('failed');
        assert.equal(await lua('return failed'),
                     'Camera:record: the browser doesn\'t allow the microphone (as the test says)');
        await page.run('refusal = "", 0');
        await lua('record("a.mp4", { microphone = "nothing" })');
        await until('failed');
        assert.equal(await lua('return failed'), 'Camera:record: there is no microphone \'nothing\'');
        assert.equal(await lua('return c.status .. tostring(c.recording)'), 'runningfalse');
        assert.equal(await downloads(), count);
    },

    async 'cancelled there is no download'() {
        const count = await downloads();
        await recordFor(1.5, '{ microphone = "default" }');
        await lua('future:cancel()');
        await until('not c.recording');
        await recordFor(1.5);
        await lua('c:stopRecording() future:cancel()'); // while its file is finished
        await wait(2500);
        assert.equal(await downloads(), count);
        assert.equal(await lua('return r'), 'nil');
        assert.deepEqual([await live('audio'), await live('video')], [0, 1]);
        assert.equal(await page.run('Object.keys(imluiRecording.all).length'), 0);
    },

    async 'stopped before its first picture there is no file'() {
        const count = await downloads();
        await lua('record("a.mp4") c:stopRecording()');
        await until('failed');
        assert.equal(await lua('return failed'), 'Camera:record: it was stopped before its first picture');
        assert.equal(await downloads(), count);
    },

    async 'the element hidden: off, with what was recorded'() {
        for (const options of ['nil', '{ mirrored = false, microphone = "default" }']) {
            await recordFor(1.5, options);
            await lua('setVisible(false)');
            const { told } = await checkedFile();
            assert.equal(told.ended, 'off');
            assert.ok(told.message && told.duration > 1, told.message);
            assert.deepEqual([await live('audio'), await live('video')], [0, 0]);
            await lua('setVisible(true)');
            await until('c.status == "running"');
        }
    },

    async 'the window minimized, as the browser does it: the file is there before anybody sees the page again'() {
        const { windowId } = await page.send('Browser.getWindowForTarget');
        const minimized = (on) => page.send('Browser.setWindowBounds',
            { windowId, bounds: { windowState: on ? 'minimized' : 'normal' } });
        const count = await downloads();
        await recordFor(1.5, '{ microphone = "default" }');
        await minimized(true);
        await page.until('hidden', () => page.run('document.hidden'));
        await page.until('the download', async () => await downloads() === count + 1);
        assert.equal(await page.run('document.hidden'), true);
        await minimized(false);
        assert.equal((await checkedFile()).told.ended, 'off');
        await until('c.status == "running"');
    },

    async 'nobody sees the page: off, with what was recorded'() {
        for (const options of ['nil', '{ mirrored = false, microphone = "default" }']) {
            await recordFor(1.5, options);
            const count = await downloads();
            await hidden(true);
            assert.equal(await live('video'), 0); // at once
            await page.until('the download', async () => await downloads() === count + 1);
            await hidden(false);
            const { told } = await checkedFile();
            assert.deepEqual([told.ended, told.message], ['off', 'the app left the foreground']);
            await until('c.status == "running"');
        }
    },

    async 'another resolution or another size of its pictures: changed'() {
        await recordFor(1.5);
        await lua('c.resolution = { width = 640, height = 480 }');
        let { told } = await checkedFile();
        assert.deepEqual([told.ended, told.width, told.height], ['changed', 1280, 720]);
        await until('c.status == "running" and c.videoWidth == 640');
        await recordFor(1.5);
        await page.run('Object.values(imluiCamera.all)[0].element.dispatchEvent(new Event("resize")), 0'); // a turned phone
        ({ told } = await checkedFile());
        assert.deepEqual([told.ended, told.message, told.width],
                         ['changed', 'the camera\'s pictures have another size now', 640]);
        assert.equal(await lua('return c.status'), 'running');
    },

    async 'the camera or the microphone unplugged: lost'() {
        for (const options of ['nil', '{ mirrored = false }', '{ mirrored = false, microphone = "default" }']) {
            await recordFor(1.5, options);
            await endTrack('video');
            const { told } = await checkedFile();
            assert.deepEqual([told.ended, told.message], ['lost', 'the camera was unplugged'], options);
            await until('c.status == "running"');
        }
        await recordFor(1.5, '{ microphone = "default" }');
        await endTrack('audio');
        const { told, file } = await checkedFile();
        assert.deepEqual([told.ended, told.message], ['lost', 'the sound ended: the microphone was unplugged']);
        assert.ok(file.sound > 1);
        assert.equal(await lua('return c.status'), 'running');
    },

    async 'a browser without H.264 writes a WebM, and says so'() {
        await page.run(`MediaRecorder.isTypeSupported = (type) =>
            !type.includes('mp4') && Object.getPrototypeOf(MediaRecorder).isTypeSupported(type), 0`);
        for (const options of ['nil', '{ mirrored = false, microphone = "default" }']) {
            await recordFor(2, options, 'my.first.mp4');
            const { told, file } = await stopped();
            assert.deepEqual([told.path, told.format], ['my.first.webm', 'webm']);
            assert.equal(file.sound > 1, options !== 'nil');
            console.log(`        ${await page.run('recorders.at(-1).recorder.mimeType')}: told ${told.duration} s, ` +
                        `is ${file.duration} s, in its header: ${file.headed}`);
        }
        await page.run('MediaRecorder.isTypeSupported = () => false, 0');
        await lua('record("a.mp4")');
        await until('failed');
        assert.equal(await lua('return failed'), 'Camera:record: this browser records no video');
        await page.run('delete MediaRecorder.isTypeSupported, 0');
    },

    async 'an encoder that fails: failed, with what was recorded'() {
        const gaveUp = `recorders.at(-1).recorder.dispatchEvent(
            Object.assign(new Event('error'), { error: new DOMException('the encoder gave up') })), 0`;
        for (const options of ['nil', '{ mirrored = false, microphone = "default" }']) {
            await recordFor(1.5, options);
            await page.run(gaveUp);
            const { told, file } = await checkedFile();
            assert.deepEqual([told.ended, told.message], ['failed', 'the encoder gave up']);
            assert.ok(told.duration > 1 && file.duration > 1);
            assert.equal(await lua('return c.status .. tostring(c.recording)'), 'runningfalse');
        }
        const count = await downloads();
        await page.run('window.SomeBlob = Blob, window.Blob = function() { return new SomeBlob(); }, 0'); // nothing came
        await recordFor(1.5);
        await page.run(gaveUp);
        await until('failed');
        await page.run('window.Blob = SomeBlob, 0');
        assert.equal(await lua('return failed'), 'Camera:record: the encoder gave up');
        assert.equal(await downloads(), count);
    },

    async 'without room in the browser there is no download, which is told'() {
        const count = await downloads();
        await recordFor(1.5);
        await page.run(`window.kept = Blob.prototype.arrayBuffer,
                        Blob.prototype.arrayBuffer = () => Promise.reject(new DOMException('gone', 'NotReadableError')), 0`);
        await lua('c:stopRecording()');
        await until('failed');
        await page.run('Blob.prototype.arrayBuffer = kept, 0');
        assert.equal(await lua('return failed'), 'Camera:record: the browser has no room for it');
        assert.equal(await downloads(), count);
    },

    async 'a longer one comes in pieces and is as long as it was'() {
        await recordFor(12, '{ microphone = "default", quality = "low" }');
        const { told, file } = await stopped();
        console.log(`        ${told.duration} s, ${told.size} bytes, sound ${file.sound} s`);
        assert.ok(told.duration > 11.5 && told.duration < 15);
        assert.ok(Math.abs(file.sound - file.duration) < 0.5);
    },

    async 'an app that quits still leaves the file'() { // the last one: there is no app after it
        const count = await downloads();
        await recordFor(1.5, '{ microphone = "default" }');
        await lua('quit()');
        await page.until('the download', async () => await downloads() === count + 1);
        assert.ok((await page.run('look()')).duration > 1);
        assert.deepEqual([await live('audio'), await live('video')], [0, 0]);
        await wait(100); // what its end left for later
    },
};

const silent = {
    async 'without the microphone feature it records without sound, and sound fails with what to add'() {
        await permission('camera', 'granted');
        await permission('microphone', 'granted');
        await show();
        await lua('record("a.mp4", { microphone = "default" })');
        await until('failed');
        assert.equal(await lua('return failed'), 'Camera:record: a recording with sound needs the microphone feature: ' +
                     'add it to the app\'s FEATURES (imlui_add_app), or leave `microphone` out');
        assert.equal(await page.run('typeof imluiMicrophone'), 'undefined');
        await recordFor(1.5);
        assert.equal((await stopped()).file.sound, 0);
    },
};

let failures = 0;
const runAll = async (all, folder) => {
    site = await serve([folder]);
    page = await openPage(chrome, `${site.url}/index.html`, { before });
    try {
        await page.until('the app to start', () => lua('return 1').catch(() => false), 60000);
        for (const [name, check] of Object.entries(all)) {
            try {
                await check();
                console.log(`ok      ${name}`);
            } catch (error) {
                ++failures;
                console.log(`FAILED  ${name}\n${error.stack}`);
            }
        }
        const exceptions = page.console.filter((line) => /^exception: /.test(line));
        if (exceptions.length) {
            ++failures;
            console.log(`FAILED  the page's console:\n${exceptions.join('\n')}`);
        }
    } finally {
        await page.close();
        site.close();
    }
};
await runAll(checks, app);
await runAll(silent, silentApp);
console.log(failures ? `${failures} failed` : 'all passed');
process.exitCode = failures ? 1 : 0;
