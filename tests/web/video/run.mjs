// The Video element in a real browser (web.video, tests/web/CMakeLists.txt): the browser plays the clips of the native
// tests in the app beside this file, and each check looks at the element's properties and at the page's pixels.
//   node run.mjs <the app's folder> <tests/features/video/data> [<screenshot.png>] [--gpu]
// Exits with 77 (skipped) without a Chrome. --gpu: the machine's own graphics, not a software renderer.
import assert from 'node:assert/strict';
import { readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { findChrome, openPage, serve, wait } from '../browser.mjs';

const args = process.argv.slice(2).filter((arg) => arg !== '--gpu');
const [app, clips, screenshotFile] = args;
const chrome = findChrome();
if (!chrome) {
    console.log('skipped: no Chrome (set CHROME to its program)');
    process.exit(77);
}

const site = await serve([app, clips], {
    answer(request, response) {
        if (request.url === '/broken.mp4') return !!response.end('this is no video');
        if (request.url === '/whole.mp4') { // whatever part is asked for: no seeking in it
            response.writeHead(200, { 'Content-Type': 'video/mp4' });
            return !!response.end(readFileSync(join(clips, 'tracks.mp4')));
        }
        if (request.url === '/silence.mp4') return true; // never an answer
        if (request.url === '/cut.mp4') { // the connection breaks after the first bytes
            response.writeHead(200, { 'Content-Type': 'video/mp4', 'Content-Length': 100000 });
            response.write('x');
            setTimeout(() => response.destroy(), 100);
            return true;
        }
        return false;
    },
});
const open = await serve([clips], { headers: { 'Access-Control-Allow-Origin': '*' } });
const closed = await serve([clips]);

// What the page makes and lets go.
const before = `
    window.videos = [];
    window.blobs = new Set();
    window.blobType = null; // the last one's
    const { createElement } = Document.prototype;
    Document.prototype.createElement = function(name, ...rest) {
        const element = createElement.call(this, name, ...rest);
        if (name === 'video') videos.push(element);
        return element;
    };
    const { createObjectURL, revokeObjectURL } = URL;
    URL.createObjectURL = (blob) => {
        const url = createObjectURL(blob);
        blobs.add(url);
        blobType = blob.type;
        return url;
    };
    URL.revokeObjectURL = (url) => { blobs.delete(url); revokeObjectURL(url); };
    window.locks = []; // the screen's, as they are asked for and let go
    if (navigator.wakeLock) {
        const { request } = WakeLock.prototype;
        WakeLock.prototype.request = async function(kind) {
            locks.push(kind);
            const lock = await request.call(this, kind);
            lock.addEventListener('release', () => locks.push('released'));
            return lock;
        };
    }
    // A headless Chrome grants no full screen: here is one that only says so. leaveFullscreen(): its user's Escape.
    window.inFullscreen = null;
    const fullscreenIs = (element) => new Promise((done) => setTimeout(() => {
        inFullscreen = element;
        (element ?? document).dispatchEvent(new Event('fullscreenchange', { bubbles: true }));
        done();
    }, 50));
    Object.defineProperty(Document.prototype, 'fullscreenElement', { get: () => inFullscreen });
    Element.prototype.requestFullscreen = function() {
        return navigator.userActivation.isActive ? fullscreenIs(this) : Promise.reject(new TypeError('no click'));
    };
    window.leaveFullscreen = () => fullscreenIs(null);
    Document.prototype.exitFullscreen = leaveFullscreen;
    window.uploads = 0;
    const { texImage2D } = WebGL2RenderingContext.prototype;
    WebGL2RenderingContext.prototype.texImage2D = function(...given) {
        if (given.at(-1) instanceof HTMLVideoElement) uploads++;
        return texImage2D.apply(this, given);
    };`;

let page;
const lua = async (code) => {
    const answer = await page.run(`(() => {
        const code = stringToNewUTF8(${JSON.stringify(code)});
        const answer = UTF8ToString(Module._imlui_test_run(code));
        _free(code);
        return answer;
    })()`);
    assert.doesNotMatch(answer, /^error: |^no answer$/);
    return answer;
};
const until = (condition, ms) =>
    page.until(condition, async () => await lua(`return ${condition}`) === 'true', ms).catch(async (error) => {
        error.message += `\n${await lua('return v and table.concat({ v.status, tostring(v.playing), v.position, ' +
                                        'events.playing, table.concat(events.errors, "|") }, " ")')}`;
        throw error;
    });
const number = async (expression) => Number(await lua(`return ${expression}`));
const near = (value, wanted, by, what) => assert.ok(Math.abs(value - wanted) <= by, `${what}: ${value}, not ${wanted}`);
/** Shows `Video { <props> }` as `v`, whose properties are there after its first frame. */
const video = async (props) => {
    await lua(`v = video { ${props} } show(v)`);
    await until('v.status ~= nil');
};
/** What picture N of plain.mp4 looks like right of its white quarter (data/README.md). */
const gray = (picture) => Math.min(255, Math.round(20 * picture * 255 / 219));
const grayAt = async (x, y) => (await page.colors([x, y]))[0][0];
const untilGray = (wanted, x, y) => page.until(`the gray ${wanted} at ${x}, ${y}`,
    async () => Math.abs(await grayAt(x, y) - wanted) <= 8);

const checks = {
    async 'sound is refused before a click: playing turns false, no error'() {
        await video(`"${site.url}/plain.mp4", autoplay = true`);
        await until('events.playing == "+-"');
        assert.equal(await lua('return v.playing'), 'false');
        await until('v.status == "ready"');
        await wait(300);
        assert.equal(await lua('return v.status .. #events.errors .. events.ended'), 'ready00');
        assert.equal(await number('v.position'), 0);
        assert.ok(page.console.some((line) => /doesn't let '.*plain\.mp4' start/.test(line)), page.console.join('\n'));
        // A function that goes on saying true doesn't make it try again and again.
        await lua('on = true');
        await video('"app:/clips/plain.mp4", playing = function() return on end');
        await until('events.playing == "-"');
        await wait(300);
        assert.equal(await lua('return events.playing'), '-');
    },

    async 'muted autoplay plays, and is stopped when it gets loud without a click'() {
        await video(`"${site.url}/plain.mp4", autoplay = true, muted = true, loop = true`);
        await until('v.playing and v.position > 0.2');
        await lua('v.muted = false');
        await until('not v.playing');
        assert.equal(await lua('return v.status .. #events.errors'), 'ready0');
    },

    async 'the paused first picture, its size and length'() {
        await video(`"${site.url}/plain.mp4"`);
        await until('v.status == "ready" and v.duration > 0');
        near(await number('v.duration'), 1, 0.05, 'duration');
        assert.equal(await lua('return v.videoWidth .. "x" .. v.videoHeight .. tostring(v.playing)'), '160x96false');
        await untilGray(255, 20, 20);
        await untilGray(gray(0), 120, 70);
    },

    async 'after a click it plays with sound to its end, and again from the start'() {
        await page.click(700, 500);
        const uploads = await page.run('uploads');
        await lua('events.playing = "" v:play()');
        const seen = new Set();
        await page.until('its end', async () => {
            seen.add(await grayAt(120, 70));
            return await lua('return events.ended') === '1';
        });
        assert.ok(seen.size >= 4, `saw the grays ${[...seen]}`);
        assert.ok(await page.run('uploads') - uploads >= 6, 'uploads');
        assert.equal(await lua('return tostring(v.playing) .. v.status .. events.playing'), 'falseready+-');
        assert.equal(await lua('return v.position == v.duration'), 'true');
        await untilGray(gray(9), 120, 70);
        await lua('v:play()');
        await until('v.playing and v.position > 0 and v.position < 0.6');
    },

    async 'pause holds the place, a seek shows the picture there'() {
        await video(`"${site.url}/plain.mp4", playing = true`);
        await until('v.position > 0.2');
        await lua('v:pause()');
        await wait(100);
        const at = await number('v.position');
        const uploads = await page.run('uploads');
        await wait(300);
        assert.equal(await number('v.position'), at);
        assert.equal(await page.run('uploads'), uploads);
        for (const [place, picture] of [[0.75, 7], [0.25, 2], [0, 0]]) {
            await lua(`v.position = ${place}`);
            await untilGray(gray(picture), 120, 70);
            near(await number('v.position'), place, 0.001, 'position');
        }
        await lua('v.position = 50');
        await until('v.position == v.duration');
        assert.equal(await lua('return events.ended'), '0');
        await lua('v:stop()');
        await until('v.position == 0');
    },

    async 'a source that can\'t seek plays on'() {
        const told = () => page.console.filter((line) => /can't go to another place/.test(line)).length;
        const before = told();
        await video(`"${site.url}/whole.mp4", playing = true, position = 2`);
        await until('v.position > 0.3 and v.position < 1.5');
        for (const place of [2.8, 0.1]) {
            const at = await number('v.position');
            await lua(`v.position = ${place}`);
            await wait(150);
            near(await number('v.position'), at + 0.25, 0.25, 'position');
        }
        assert.equal(await lua('return v.status .. tostring(v.playing) .. #events.errors'), 'readytrue0');
        await until('events.ended == 1');
        assert.equal(told() - before, 1);
        await lua('v:play()');
        await until('v.playing and v.position > 0.1 and v.position < 1.5');
    },

    async 'it starts at a position given with the source'() {
        await video(`"${site.url}/plain.mp4", position = 0.55`);
        await untilGray(gray(5), 120, 70);
        near(await number('v.position'), 0.55, 0.001, 'position');
    },

    async 'a loop starts over and never ends'() {
        await video(`"${site.url}/plain.mp4", loop = true, autoplay = true`);
        for (let i = 0; i < 2; ++i) {
            await until('v.position > 0.7');
            await until('v.position < 0.4');
        }
        assert.equal(await lua('return events.ended .. events.playing'), '0+');
        await lua('v.loop = false');
        await until('events.ended == 1');
    },

    async 'the volume, muted and the app\'s volume are the browser\'s'() {
        const sound = () => page.run('videos.at(-1).volume + " " + videos.at(-1).muted');
        await lua('v.volume = 0.5');
        await page.until('half', async () => await sound() === '0.5 false');
        await lua('audio.volume = 0.5');
        await page.until('a quarter', async () => await sound() === '0.25 false');
        await lua('v.muted = true');
        await page.until('muted', async () => await sound() === '0 true');
        await lua('audio.volume = 1 v.muted = false v.volume = 3');
        await page.until('the most', async () => await sound() === '1 false');
    },

    async 'the rate is the browser\'s, the pitch kept'() {
        await video(`"${site.url}/bframes.mp4", loop = true, playing = true, playbackRate = 2`);
        const rate = () => page.run('videos.at(-1).playbackRate + " " + videos.at(-1).preservesPitch');
        await until('v.position > 0.1');
        assert.equal(await rate(), '2 true');
        await lua('v.playbackRate = 0.5');
        await page.until('half', async () => await rate() === '0.5 true');
        await lua('v.playbackRate = 100');
        await page.until('the most', async () => await rate() === '4 true');
        assert.equal(await lua('return tostring(v.playing) .. #events.errors'), 'true0');
    },

    async 'how much has loaded, from where it is'() {
        await video(`"${site.url}/plain.mp4"`);
        await until('v.status == "ready" and v.bufferedPosition == v.duration');
        // The clips are too small for a slow server to leave the browser something to begin with.
        await page.run(`Object.defineProperty(videos.at(-1), 'buffered', { configurable: true, value:
            { length: 2, start: (i) => [0, 0.7][i], end: (i) => [0.4, 0.9][i] } }),
            videos.at(-1).dispatchEvent(new Event('progress'))`);
        await until('v.bufferedPosition == 0.4');
        await lua('v.position = 0.75');
        await until('v.bufferedPosition == 0.9');
        await lua('v.position = 0.55');
        await until('v.bufferedPosition == 0.55');
        await video('"clips/plain.mp4"');
        await until('v.status == "ready" and v.bufferedPosition == v.duration');
    },

    async 'what decodes it, which no browser tells'() {
        await video(`"${site.url}/plain.mp4", playing = true`);
        await until('v.position > 0.1');
        assert.equal(await lua('return v.decoding'), 'unknown');
        // The browser chooses: another decoder is taken, and changes nothing.
        assert.equal(await lua('local was = v.decoder; v.decoder = "software"; return was .. " " .. v.decoder'),
                     'auto software');
        assert.equal(await lua('return v.decoding'), 'unknown');
    },

    async 'its sounds, which a browser as it comes doesn\'t tell'() {
        await video(`"${site.url}/tracks.mp4", audioTrack = 2`);
        await until('v.status == "ready"');
        if (await page.run('"audioTracks" in videos.at(-1)')) return; // it does by now
        await until('v.audioTrack == "default"');
        assert.equal(await lua('return #v.audioTracks .. #events.errors'), '00');
    },

    async 'its sounds where the browser tells'() {
        const own = await page.run(`'audioTracks' in HTMLMediaElement.prototype`);
        await page.run(`window.kept = Object.getOwnPropertyDescriptor(HTMLMediaElement.prototype, 'audioTracks'),
            Object.defineProperty(HTMLMediaElement.prototype, 'audioTracks', { configurable: true, get() {
                return this.sounds ??= [{ language: 'eng', label: 'Commen\\ntary', enabled: false },
                                        { language: 'de', label: '', enabled: true }];
            } }), 0`);
        const enabled = () => page.run('videos.at(-1).sounds.map(({ enabled }) => enabled).join(" ")');
        await video(`"${site.url}/tracks.mp4", loop = true`);
        await until('v.audioTrack == 2');
        assert.equal(await lua(`local texts = {}
            for _, t in ipairs(v.audioTracks) do
                texts[#texts + 1] = table.concat({ t.index, t.language, t.label, t.channels }, ",")
            end
            return table.concat(texts, ";")`), '1,en,Commen tary,0;2,de,,0');
        await lua('v:play() v.audioTrack = 1');
        await page.until('the first', async () => await enabled() === 'true false');
        await lua('v.audioTrack = 3');
        await until('v.audioTrack == 1');
        await lua('v.audioTrack = "default"');
        await until('v.audioTrack == 2');
        assert.equal(await enabled(), 'false true');
        await video(`"${site.url}/tracks.mp4", audioTrack = 1`);
        await page.until('the first', async () => await enabled() === 'true false');
        await page.run(own ? 'Object.defineProperty(HTMLMediaElement.prototype, "audioTracks", kept), 0'
                           : 'delete HTMLMediaElement.prototype.audioTracks, 0');
    },

    async 'its poster is there until it plays, and again after a stop'() {
        const red = async (x, y) => {
            const [r, g] = (await page.colors([x, y]))[0];
            return r > 200 && g < 60;
        };
        await video(`"${site.url}/plain.mp4", poster = "poster.png", fillMode = "stretch"`);
        await until('v.status == "ready"');
        await page.until('the poster', () => red(120, 70));
        await lua('v:play()');
        await until('v.position > 0.2');
        assert.equal(await red(120, 70), false);
        await lua('v:stop()');
        await page.until('the poster again', () => red(120, 70));
    },

    async 'its subtitles are drawn at their times'() {
        // On the white quarter, stretched over the element's lower left: a dark box with white letters in it.
        const box = async () => {
            const points = [];
            for (let x = 200; x < 280; x += 2) points.push([x, 268]);
            const reds = (await page.colors(...points)).map(([r]) => r);
            return Math.max(...reds) - Math.min(...reds) > 120;
        };
        await video(`"${site.url}/plain.mp4", subtitles = "text.srt", fillMode = "stretch", width = 480, height = 288`);
        await until('v.status == "ready"');
        assert.equal(await lua('return v.subtitleText'), '');
        assert.equal(await box(), false);
        await lua('v.position = 0.3');
        await until('v.subtitleText == "Two"');
        await page.until('the text', box);
        await lua('v.showSubtitles = false');
        await page.until('none', async () => !await box());
        await lua('v.showSubtitles = true v.position = 0.5');
        await until('v.subtitleText == ""');
        await lua('texts = "" v.onSubtitleTextChanged = function(_, t) texts = texts .. t .. "." end ' +
                  'v.position = 0 v.playbackRate = 0.5 v:play()');
        await until('events.ended == 1');
        assert.equal(await lua('return texts'), 'Two..Seven..');
        await lua('v.subtitles = "none.srt"');
        await until('v.subtitleText == ""');
        assert.equal(await lua('return v.status .. #events.errors'), 'ready0');
    },

    async 'its picture is taken: shown by an Image, downloaded, upright'() {
        await page.run(`window.downloads = [], HTMLAnchorElement.prototype.click = function() {
            downloads.push(this.download);
            fetch(this.href).then((r) => (URL.revokeObjectURL(this.href), r.blob())).then((blob) => createImageBitmap(blob)).then((bitmap) => {
                const canvas = new OffscreenCanvas(bitmap.width, bitmap.height), context = canvas.getContext('2d');
                context.drawImage(bitmap, 0, 0);
                window.picture = { width: bitmap.width, height: bitmap.height,
                                   red: (x, y) => context.getImageData(x, y, 1, 1).data[0] };
            });
        }, 0`);
        const take = () => lua('got, failed = nil, nil ' +
            'v:capture():next(function(p) got = p end, function(e) failed = tostring(e) end)');
        await video(`"${site.url}/silence.mp4"`);
        await take();
        await until('failed ~= nil');
        assert.equal(await lua('return failed'), 'Video:capture: there is no picture yet');
        await video(`"${site.url}/plain.mp4", position = 0.55`);
        await untilGray(gray(5), 120, 70);
        await take();
        await until('got ~= nil');
        assert.equal(await lua('return got.width .. "x" .. got.height'), '160x96');
        await lua('got:save("shot.png"):next(function(p) saved = p end)');
        await page.until('the download', () => page.run('!!window.picture'));
        await until('saved == "shot.png"');
        assert.deepEqual(await page.run('[downloads.join(), picture.width, picture.height]'), ['shot.png', 160, 96]);
        near(await page.run('picture.red(120, 70)'), gray(5), 8, 'its gray');
        near(await page.run('picture.red(20, 20)'), 255, 8, 'its white');
        await lua('i = Image { got.source, width = 160, height = 96 } show(i)');
        await until('i.status == "ready"');
        await untilGray(gray(5), 120, 70);
        await untilGray(255, 20, 20);

        // A turned one, whose white quarter is at the bottom left.
        await page.run('delete window.picture, 0');
        await video(`"${site.url}/turned.mp4"`);
        await untilGray(255, 20, 140);
        await take();
        await until('got ~= nil');
        await lua('got:save("turned.jpg")');
        await page.until('the download', () => page.run('!!window.picture'));
        assert.deepEqual(await page.run('[picture.width, picture.height]'), [96, 160]);
        near(await page.run('picture.red(20, 140)'), 255, 8, 'its white');
        assert.ok(await page.run('picture.red(20, 20)') < 24 && await page.run('picture.red(75, 140)') < 24);

        // One whose pixels aren't square, gray to its edges: as wide as it is shown.
        await page.run('delete window.picture, 0');
        await video(`"${site.url}/wide.mp4"`);
        await untilGray(128, 150, 45);
        await take();
        await until('got ~= nil');
        assert.equal(await lua('return got.width .. "x" .. got.height'), '160x90');
        await lua('got:save("wide.png")');
        await page.until('the download', () => page.run('!!window.picture'));
        assert.deepEqual(await page.run('[picture.width, picture.height]'), [160, 90]);
        const across = await page.run('[2, 60, 115, 125, 157].map((x) => picture.red(x, 45))');
        assert.ok(across.every((red) => Math.abs(red - 128) <= 8), `its gray from left to right: ${across}`);
        await lua('got, i = nil, nil');
        assert.equal(await page.run('blobs.size'), 0);
        await page.run('delete HTMLAnchorElement.prototype.click, 0');
    },

    async 'the screen is kept on while it plays where it is seen'() {
        await lua('show(nil)');
        await wait(200);
        await page.run('locks.length = 0');
        const locks = () => page.run('locks.join(" ")');
        await video(`"${site.url}/plain.mp4", loop = true`);
        await until('v.status == "ready"');
        assert.equal(await locks(), '');
        await lua('v:play()');
        await page.until('a lock', async () => await locks() === 'screen');
        await lua('v:pause()');
        await page.until('none', async () => await locks() === 'screen released');
        await lua('v:play()');
        await page.until('another', async () => await locks() === 'screen released screen');
        await lua('setVisible(false)');
        await page.until('none while hidden', async () => await locks() === 'screen released screen released');
        await lua('setVisible(true)');
    },

    async 'a resource plays from memory'() {
        await video('"clips/plain.mp4", playing = true');
        await until('v.position > 0.3');
        assert.equal(await page.run('blobs.size'), 1);
        assert.match(await page.run('videos.at(-1).src'), /^blob:/);
        assert.equal(await page.run('blobType'), 'video/mp4');
        await until('events.ended == 1');
        await untilGray(gray(9), 120, 70);
        await video(`"${site.url}/plain.mp4"`);
        await until('v.status == "ready"');
        await lua('collectgarbage() collectgarbage()');
        await page.until('its bytes gone', async () => await page.run('blobs.size') === 0);
    },

    async 'a resource of sound alone plays from memory, its type told from its first bytes'() {
        for (const [source, type] of [['sounds/tone.wav', 'audio/wav'], ['sounds/tone.ogg', 'audio/ogg'],
                                      ['clips/tone.ogg', 'audio/ogg'], ['sounds/tone.mp3', 'audio/mpeg'],
                                      ['sounds/tone.flac', 'audio/flac']]) {
            await video(`"${source}", playing = true`);
            await until('events.ended == 1');
            assert.equal(await page.run('blobType'), type, source);
            assert.equal(await lua('return v.status .. v.videoWidth .. #events.errors'), 'ready00', source);
            assert.ok(await number('v.duration') > 0.2, source);
        }
    },

    async 'the types of other files'() {
        for (const [start, type] of [['\\0\\0\\0 ftypM4A ', 'audio/mp4'], ['\\x1aE\\xdf\\xa3', 'video/webm'],
                                     ['OggS' + '\\0'.repeat(25) + '\\x80theora', 'video/ogg'],
                                     ['\\xff\\xfb\\x90', 'audio/mpeg'], ['', ''], ['what is this', '']])
            assert.equal(await page.run(`imluiVideo.mediaType(Uint8Array.from('${start}', (c) => c.charCodeAt(0)))`),
                         type, start);
    },

    async 'a file of the page\'s memory plays'() {
        await page.run(`fetch('/plain.mp4').then((r) => r.arrayBuffer())
            .then((bytes) => FS.writeFile('/tmp/picked.mp4', new Uint8Array(bytes)))`);
        await video('"/tmp/picked.mp4", playing = true');
        await until('events.ended == 1');
        await video('"/tmp/nothing.mp4", playing = true');
        await until('v.status == "error" and not v.playing');
        assert.match(await lua('return events.errors[1]'), /can't play '\/tmp\/nothing\.mp4': there is no such file/);
    },

    async 'a turned recording is upright, turned once'() {
        await video(`"${site.url}/turned.mp4"`);
        await until('v.videoWidth == 96 and v.videoHeight == 160');
        // A quarter counterclockwise: the white quarter is at the bottom left.
        await untilGray(255, 20, 140);
        assert.ok(await grayAt(20, 20) < 20 && await grayAt(75, 20) < 20 && await grayAt(75, 140) < 20);
    },

    async 'another site\'s video plays when that allows it'() {
        await video(`"${open.url}/plain.mp4", playing = true`);
        await untilGray(255, 20, 20);
        await until('events.ended == 1');
    },

    async 'what can\'t be played says why'() {
        for (const [source, why] of [
            [`${closed.url}/plain.mp4`, /its server doesn't let other sites' pages read it \(CORS/],
            [`${site.url}/missing.mp4`, /the server answers 404/],
            [`${site.url}/broken.mp4`, /not a video or sound this browser can read, or damaged/],
            [`${site.url}/cut.mp4`, /damaged|connection/],
            ['http://127.0.0.1:1/plain.mp4', /no connection, or the browser blocks the address/],
        ]) {
            await video(`"${source}", playing = true`);
            await until('v.status == "error" and not v.playing');
            const message = await lua('return table.concat(events.errors, "|")');
            assert.match(message, why);
            assert.ok(message.startsWith(`can't play '${source}': `) && !message.includes('|'), message);
        }
        await video(`"${site.url}/silence.mp4", playing = true`);
        await wait(300);
        assert.equal(await lua('return v.status .. tostring(v.playing)'), 'loadingtrue');
    },

    async 'nothing to play is buffering, once it lasts'() {
        await video(`"${site.url}/plain.mp4", loop = true, playing = true`);
        await until('v.position > 0');
        // The clips are too small for a slow server to leave the browser something to begin with.
        await page.run(`Object.defineProperty(videos.at(-1), 'readyState', { value: 2, configurable: true }), 0`);
        await until('v.status == "buffering"');
        assert.equal(await lua('return tostring(v.playing)'), 'true');
        await page.run('delete videos.at(-1).readyState, 0');
        await until('v.status == "ready"');
    },

    async 'not shown it plays on without pictures, and comes back at its place'() {
        await video(`"${site.url}/bframes.mp4", loop = true, autoplay = true`);
        await until('v.position > 0.1');
        await lua('setVisible(false)');
        await wait(300);
        const uploads = await page.run('uploads');
        const [from, before] = await page.run('[videos.at(-1).currentTime, videos.at(-1).paused]');
        await wait(350);
        assert.equal(await page.run('uploads'), uploads);
        assert.equal(before, false);
        assert.notEqual(await page.run('videos.at(-1).currentTime'), from);
        await lua('setVisible(true)');
        await page.until('pictures', async () => await page.run('uploads') > uploads);
        // And its end is heard of.
        await lua('setVisible(false) v.loop = false');
        await until('events.ended == 1');
        await lua('setVisible(true)');
    },

    async 'dropped it pauses, collected it is gone'() {
        await video('"clips/bframes.mp4", loop = true, autoplay = true');
        await until('v.position > 0.1');
        await page.run('window.last = videos.at(-1), 0');
        await lua('show(nil)');
        await until('not v.playing');
        assert.equal(await page.run('last.paused'), true);
        const textures = () => page.run('GL.textures.filter((texture) => texture).length');
        const with1 = await textures();
        await lua('v = nil collectgarbage() collectgarbage()');
        await page.until('nothing left', async () => await page.run('blobs.size') === 0 &&
                         await page.run('videos.every((video) => !video.getAttribute("src"))'));
        assert.equal(await page.run('last.networkState'), 0);
        await page.until('its texture gone', async () => await textures() === with1 - 1);
    },

    async 'a reload of the scripts leaves nothing behind'() {
        for (let i = 0; i < 3; ++i) {
            await video('"clips/plain.mp4", loop = true, autoplay = true');
            await until('v.position > 0.1');
            const made = await page.run('videos.length');
            await lua('require("imlui").reload { fresh = true }');
            await page.until('the reload', async () => await lua('return v == nil') === 'true');
            assert.equal(await page.run('videos.length'), made);
        }
        assert.equal(await page.run('blobs.size'), 0);
        assert.equal(await page.run('videos.filter((video) => video.getAttribute("src")).length'), 0);
    },

    async 'the browser pausing it is told; for a hidden page it goes on afterwards'() {
        await video(`"${site.url}/bframes.mp4", loop = true, autoplay = true`);
        await until('v.position > 0.1');
        await page.run('videos.at(-1).pause()'); // a media key's doing
        await until('not v.playing');
        await lua('v:play()');
        await until('v.playing');
        await page.run(`Object.defineProperty(document, 'hidden', { value: true, configurable: true }),
                        videos.at(-1).pause()`);
        await wait(200);
        assert.equal(await lua('return tostring(v.playing)'), 'true');
        await page.run(`delete document.hidden, document.dispatchEvent(new Event('visibilitychange')), 0`);
        await page.until('it to go on', async () => !await page.run('videos.at(-1).paused'));
        assert.equal(await lua('return events.playing'), '+-+');
    },

    async 'a lost WebGL context gets its picture again'() {
        await video(`"${site.url}/plain.mp4", position = 0.55`);
        await untilGray(gray(5), 120, 70);
        await page.run(`(window.lose = GL.currentContext.GLctx.getExtension('WEBGL_lose_context')).loseContext(), 0`);
        await wait(300);
        await page.run('lose.restoreContext(), 0');
        await untilGray(gray(5), 120, 70);
        await untilGray(255, 20, 20);
    },

    async 'without requestVideoFrameCallback (older browsers) the pictures come too'() {
        await page.run(`window.kept = HTMLVideoElement.prototype.requestVideoFrameCallback,
                        delete HTMLVideoElement.prototype.requestVideoFrameCallback, 0`);
        await video(`"${site.url}/plain.mp4"`);
        await untilGray(255, 20, 20);
        const uploads = await page.run('uploads');
        await lua('v:play()');
        await until('events.ended == 1');
        assert.ok(await page.run('uploads') - uploads >= 6);
        await untilGray(gray(9), 120, 70);
        await lua('v.position = 0.25');
        await untilGray(gray(2), 120, 70);
        await page.run('HTMLVideoElement.prototype.requestVideoFrameCallback = kept, 0');
    },

    async 'its controls play it'() {
        await video(`"${site.url}/plain.mp4", controls = true, loop = true, width = 480`);
        await until('v.status == "ready"');
        await page.click(20, 288 + 24);
        await until('v.playing and v.position > 0.2');
        if (screenshotFile) writeFileSync(screenshotFile, Buffer.from(await page.screenshot(), 'base64'));
        await page.click(20, 288 + 24);
        await until('not v.playing');
        // From the right: full screen, the volume's slider (72), mute.
        await page.click(480 - 40 - 8 - 72 - 20, 288 + 24);
        await until('v.muted');
        await page.until('muted', () => page.run('videos.at(-1).muted'));
        await page.click(480 - 40 - 8 - 36, 288 + 24);
        await until('not v.muted and v.volume > 0.3 and v.volume < 0.7');
        near(await page.run('videos.at(-1).volume'), await number('v.volume'), 0.001, 'volume');
        await lua('v.volume = 1');
    },

    async 'its slider seeks, and is disabled where the source can\'t'() {
        const slider = async () => (await lua('local r = rectOf(v, "position") ' +
            'return (r.x + r.width * 0.75) .. " " .. (r.y + r.height / 2)')).split(' ').map(Number);
        for (const [file, seeks] of [['plain.mp4', true], ['whole.mp4', false]]) {
            await video(`"${site.url}/${file}", controls = true, width = 480`);
            await until('v.status == "ready"');
            await wait(200);
            await page.click(...await slider());
            await wait(200);
            const at = await number('v.position / v.duration');
            if (seeks) near(at, 0.75, 0.1, file);
            else assert.equal(at, 0, file);
        }
    },

    async 'its subtitles\' button hides them and brings them back'() {
        const button = () => lua('local r = rectOf(v, "subtitles") return r and r.x + r.width / 2 or "none"');
        assert.equal(await button(), 'none');
        await lua('shows = "" v.onShowSubtitlesChanged = function(_, on) shows = shows .. tostring(on) .. "." end ' +
                  'v.subtitles = "text.srt"');
        await until('rectOf(v, "subtitles") ~= nil');
        near(Number(await button()), 480 - 48 - 24, 1, 'the button, before full screen');
        await page.click(480 - 48 - 24, 288 + 24);
        await until('not v.showSubtitles');
        await page.click(480 - 48 - 24, 288 + 24);
        await until('v.showSubtitles');
        assert.equal(await lua('return shows'), 'false.true.');
        await lua('v.subtitles = ""');
        await until('rectOf(v, "subtitles") == nil');
    },

    async 'full screen it covers the page, and leaves with the browser'() {
        const paper = await grayAt(700, 300);
        await page.click(480 - 20, 288 + 24);
        await until('v.fullscreen');
        await page.until('the browser\'s full screen', () => page.run('!!document.fullscreenElement'));
        await page.until('the video over the page', async () => await grayAt(700, 300) !== paper);
        await page.run('leaveFullscreen().then(() => 0)');
        await until('not v.fullscreen');
        await page.until('the page', async () => await grayAt(700, 300) === paper);
        // And the app takes the page out of it.
        await page.click(480 - 20, 288 + 24);
        await page.until('it again', () => page.run('!!document.fullscreenElement'));
        await lua('v.fullscreen = false');
        await page.until('none', async () => !await page.run('!!document.fullscreenElement'));
        assert.equal(await lua('return tostring(window.fullscreen)'), 'false');
    },

    async 'an app that quits leaves no video playing'() { // the last one: there is no app after it
        await video('"clips/plain.mp4", loop = true, autoplay = true');
        await until('v.position > 0.1');
        await lua('quit()');
        await page.until('nothing left', async () => await page.run('blobs.size') === 0 &&
                         await page.run('videos.every((video) => !video.getAttribute("src"))'));
        await wait(100); // what its end left for later
    },
};

let failures = 0;
try {
    page = await openPage(chrome, `${site.url}/index.html`, { before, gpu: process.argv.includes('--gpu') });
    await page.until('the app to start',
                     () => lua('return 1').catch(() => false), 60000);
    for (const [name, check] of Object.entries(checks)) {
        try {
            await check();
            console.log(`ok      ${name}`);
        } catch (error) {
            ++failures;
            console.log(`FAILED  ${name}\n${error.stack}`);
        }
    }
    const exceptions = page.console.filter((line) => /^exception: |GL_INVALID|INVALID_OPERATION/.test(line));
    if (exceptions.length) {
        ++failures;
        console.log(`FAILED  the page's console:\n${exceptions.join('\n')}`);
    }
} finally {
    await page?.close();
    for (const server of [site, open, closed]) server.close();
}
console.log(failures ? `${failures} failed` : 'all passed');
process.exitCode = failures ? 1 : 0;
