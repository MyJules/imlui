// The Camera element in a real browser (web.camera, tests/web/CMakeLists.txt), with cameras Chrome makes up (a green
// picture with a clock in it): each check looks at the element's properties, at what the page asked the browser for, and
// at the page's pixels.
//   node run.mjs <the app's folder> [<screenshot.png> [<photo.png>]] [--gpu]
// Exits with 77 (skipped) without a Chrome. --gpu: the machine's own graphics, not a software renderer.
import assert from 'node:assert/strict';
import { writeFileSync } from 'node:fs';
import { findChrome, openPage, serve, wait } from '../browser.mjs';

const args = process.argv.slice(2).filter((arg) => arg !== '--gpu');
const [app, screenshotFile, photoFile] = args;
const chrome = findChrome();
if (!chrome) {
    console.log('skipped: no Chrome (set CHROME to its program)');
    process.exit(77);
}

const site = await serve([app]);

// What the page asks for and what it got. `refusal`: a name of an error, for the next ones instead of a camera.
const before = `
    window.asked = [];
    window.tracks = [];
    window.refusal = '';
    if (navigator.mediaDevices) {
        const { getUserMedia } = MediaDevices.prototype;
        MediaDevices.prototype.getUserMedia = async function(wished) {
            asked.push(wished.video);
            if (refusal) throw new DOMException('as the test says', refusal);
            const stream = await getUserMedia.call(this, wished);
            tracks.push(...stream.getTracks());
            return stream;
        };
    }
    // What the next cameras say they can do, on top of what they can, and what they were told.
    window.abilities = null;
    window.told = [];
    window.settings = null; // and of how they are
    const { getSettings } = MediaStreamTrack.prototype;
    MediaStreamTrack.prototype.getSettings = function() { return { ...getSettings.call(this), ...settings }; };
    const { getCapabilities, applyConstraints } = MediaStreamTrack.prototype;
    MediaStreamTrack.prototype.getCapabilities = function() {
        return { ...getCapabilities.call(this), ...abilities };
    };
    MediaStreamTrack.prototype.applyConstraints = function(wished) {
        told.push(wished);
        return abilities ? Promise.resolve() : applyConstraints.call(this, wished);
    };
    window.live = () => tracks.filter(({ readyState }) => readyState === 'live').length;
    window.uploads = 0;
    const { texImage2D } = WebGL2RenderingContext.prototype;
    WebGL2RenderingContext.prototype.texImage2D = function(...given) {
        if (given.at(-1) instanceof HTMLVideoElement) uploads++;
        return texImage2D.apply(this, given);
    };`;

let page;
const lua = (code) => page.lua(code);
const until = (condition, ms) =>
    page.until(condition, async () => await lua(`return ${condition}`) === 'true', ms).catch(async (error) => {
        error.message += `\n${await lua('return c and c.status .. ": " .. table.concat(words, " ") .. " | " .. ' +
                                        'table.concat(errors, " | ")')}`;
        throw error;
    });
const live = () => page.run('live()');
const untilLive = (count) => page.until(`${count} live`, async () => await live() === count);
/** The page's permission for the camera, as its user or the browser's settings give it. */
const permission = (setting) => page.send('Browser.setPermission',
    { origin: site.url, permission: { name: 'camera' }, setting });
/** Shows `Camera { <props> }` as `c`; its words and errors from then on. */
const camera = (props) => lua(`c = camera { ${props} } show(c)`);
const running = async (props) => {
    await camera(props);
    await until('c.status == "running"');
};
const words = () => lua('return table.concat(words, " ")');
const isGreen = ([r, g, b]) => g > 100 && g > r + 60 && g > b + 60;

const checks = {
    async 'before it is allowed there is a camera without a name, and a refusal is told once'() {
        await until('changes > 0');
        assert.equal(await lua('return list()'), 'default|Camera 1|unknown|0');
        await permission('denied');
        await camera('width = 320');
        await until('c.status == "denied"');
        await wait(300);
        assert.equal(await lua('return #errors .. errors[1]'),
                     '1the browser doesn\'t allow the camera (blocked in its settings)');
        assert.equal(await page.run('asked.length'), 0);
    },

    async 'allowed later it goes on by itself, and the cameras have names'() {
        await permission('granted');
        await until('c.status == "running"');
        assert.match(await lua('return list()'), /^[0-9a-f]{20,}\|fake_device_0\|\w+\|0$/);
        assert.equal(await lua('return c.currentDevice == cameras()[1].id'), 'true');
        assert.equal(await live(), 1);
        assert.equal(await lua('return c.videoWidth .. "x" .. c.videoHeight'), '1280x720');
        assert.ok(Number(await lua('return c.videoFrameRate')) >= 15);
    },

    async 'its picture is on the page, and moves'() {
        await page.until('a green picture', async () => isGreen((await page.colors([20, 100]))[0]));
        const uploads = await page.run('uploads');
        await page.until('more pictures', async () => await page.run('uploads') > uploads + 10);
        if (screenshotFile) writeFileSync(screenshotFile, Buffer.from(await page.screenshot(), 'base64'));
    },

    async 'a photo is its whole picture, mirrored as it is shown or not'() {
        await page.run(`window.photos = {}, HTMLAnchorElement.prototype.click = function() {
            const name = this.download;
            fetch(this.href).then((r) => r.blob()).then(async (blob) => {
                const bitmap = await createImageBitmap(blob);
                const canvas = new OffscreenCanvas(bitmap.width, bitmap.height), context = canvas.getContext('2d');
                context.drawImage(bitmap, 0, 0);
                const { data } = context.getImageData(0, 0, bitmap.width, bitmap.height);
                photos[name] = { blob, width: bitmap.width, height: bitmap.height, data };
            });
        }, 0`);
        const saved = (name) => page.until(name, () => page.run(`!!photos['${name}']`));
        // As soon as it runs, before its first picture was drawn; cut off in its box.
        await lua('c.active = false');
        await until('c.status == "off"');
        await lua(`taken, failed = nil, nil
            c = camera { width = 100, height = 200, fillMode = "crop" }
            local told = c.onStatusChanged
            c.onStatusChanged = function(self, status)
                told(self, status)
                if status ~= "running" or taken then return end
                taken = { self:capture(), self:capture { mirrored = false }, self:capture { mirrored = true } }
                for i, name in ipairs { "shown.png", "seen.png", "mirrored.jpg" } do
                    taken[i]:next(function(p) return p:save(name) end):catch(function(e) failed = tostring(e) end)
                end
            end
            show(c)`);
        for (const name of ['shown.png', 'seen.png', 'mirrored.jpg']) await saved(name);
        assert.equal(await lua('return failed'), 'nil');
        assert.deepEqual(await page.run('Object.values(photos).map(({ width, height }) => [width, height])'),
                         [[1280, 720], [1280, 720], [1280, 720]]);
        // The three are of one moment: the one shown is the other with left and right swapped, pixel for pixel.
        const compared = await page.run(`(() => {
            const { shown, seen } = { shown: photos['shown.png'].data, seen: photos['seen.png'].data };
            let unlike = 0, uneven = 0;
            for (let y = 0; y < 720; y++) for (let x = 0; x < 1280; x++) for (let c = 0; c < 4; c++) {
                const at = (y * 1280 + x) * 4 + c, across = (y * 1280 + 1279 - x) * 4 + c;
                if (shown[at] !== seen[across]) unlike++;
                if (seen[at] !== seen[across]) uneven++;
            }
            return [unlike, uneven > 0, [...seen.slice(0, 4)]];
        })()`);
        assert.equal(compared[0], 0);
        assert.ok(compared[1], 'Chrome\'s picture looks the same mirrored: nothing is checked');
        assert.ok(isGreen(compared[2]), `its corner: ${compared[2]}`);
        if (photoFile)
            writeFileSync(photoFile, Buffer.from(await page.run(`photos['seen.png'].blob.arrayBuffer().then((b) => {
                let text = '';
                for (const byte of new Uint8Array(b)) text += String.fromCharCode(byte);
                return btoa(text);
            })`), 'base64'));
        await lua('c.active = false');
        await until('c.status == "off"');
        await lua('c:capture():catch(function(e) failed = tostring(e) end)');
        await until('failed ~= nil');
        assert.equal(await lua('return failed'), 'Camera:capture: the camera is off (active = false)');
        await page.run('delete HTMLAnchorElement.prototype.click, 0');
        await running('width = 320');
    },

    async 'zoomed its middle is on the page and in a photo, and the camera stays on'() {
        const opened = await page.run('asked.length');
        await page.run(`window.photos = {}, HTMLAnchorElement.prototype.click = function() {
            const name = this.download;
            fetch(this.href).then((r) => r.blob()).then(async (blob) => {
                const bitmap = await createImageBitmap(blob);
                const { width, height } = bitmap;
                const context = new OffscreenCanvas(width, height).getContext('2d');
                context.drawImage(bitmap, 0, 0);
                photos[name] = { width, height, data: context.getImageData(0, 0, width, height).data };
            });
        }, 0`);
        // Two of one camera, so that both photos are of one picture.
        await lua(`c = camera { width = 320, zoom = 2 } d = Camera { width = 320 } show(c, d)`);
        await until('c.status == "running" and d.status == "running"');
        assert.equal(await page.run('asked.length'), opened + 1);
        assert.equal(await lua('return ("%g %g %s %s"):format(c.minZoom, c.maxZoom, c.hasTorch, c.canFocus)'),
                     '1 4 false false');
        await wait(300);
        await lua(`failed = nil
            for name, one in pairs { ["near.png"] = c, ["whole.png"] = d } do
                one:capture():next(function(p) return p:save(name) end):catch(function(e) failed = tostring(e) end)
            end`);
        for (const name of ['near.png', 'whole.png']) await page.until(name, () => page.run(`!!photos['${name}']`));
        assert.equal(await lua('return failed'), 'nil');
        // How far the near one is from the middle of the whole one, and from the whole one itself.
        const [size, middle, whole] = await page.run(`(() => {
            const near = photos['near.png'], { width, height, data } = photos['whole.png'];
            let middle = 0, whole = 0, count = 0;
            for (let y = 2; y < height - 2; y += 4) for (let x = 2; x < width - 2; x += 4) {
                const at = (y * width + x) * 4;
                const from = ((height / 4 + y / 2) * width + width / 4 + x / 2) * 4;
                middle += Math.abs(near.data[at + 1] - data[from + 1]);
                whole += Math.abs(near.data[at + 1] - data[at + 1]);
                ++count;
            }
            return [[near.width, near.height, width, height], middle / count, whole / count];
        })()`);
        console.log(`        ${middle.toFixed(2)} from its middle, ${whole.toFixed(2)} from the whole`);
        assert.deepEqual(size, [1280, 720, 1280, 720]);
        assert.ok(middle < 3 && whole > middle * 3);
        await lua('c.zoom = 9');
        await until('c.zoom == 4');
        await lua('c.zoom = 1');
        await wait(200);
        assert.equal(await page.run('asked.length'), opened + 1);
        assert.equal(await live(), 1);
        await page.run('delete HTMLAnchorElement.prototype.click, 0');
    },

    async 'a camera that zooms, has a light and focuses is told to'() {
        await lua('c.active = false d.active = false');
        await untilLive(0);
        await page.run(`abilities = { zoom: { min: 100, max: 300, step: 1 }, torch: true,
                                      focusMode: ['continuous', 'single-shot'] }, told.length = 0, 0`);
        await running('width = 320, height = 180, mirrored = false');
        assert.equal(await lua('return ("%g %g %s %s"):format(c.minZoom, c.maxZoom, c.hasTorch, c.canFocus)'),
                     '1 3 true true');
        const last = () => page.run('told.at(-1)?.advanced[0]');
        await lua('c.zoom = 2 c.torch = true');
        await page.until('told', async () => (await last())?.torch);
        assert.equal((await last()).zoom, 200);
        assert.equal(await lua('return c:focusAt(240, 45)'), 'true');
        await page.until('told where', async () => (await last()).focusMode === 'single-shot');
        const { zoom, torch, pointsOfInterest: [point] } = await last();
        assert.deepEqual([zoom, torch], [200, true]);
        assert.ok(Math.abs(point.x - 0.75) < 0.01 && Math.abs(point.y - 0.25) < 0.01, JSON.stringify(point));
        await lua('c.torch = false');
        await page.until('dark', async () => (await last()).torch === false);
        await lua('c.active = false');
        await untilLive(0);
        await page.run('abilities = null, 0');
        await running('width = 320');
    },

    async 'its exposure is the camera\'s own, and a tap sets the brightness where it can\'t focus'() {
        await lua('c.active = false');
        await untilLive(0);
        // A phone's at the front, as Chrome there tells it: no focus on a point, and it knows where it looks.
        await page.run(`abilities = { exposureCompensation: { min: -2, max: 2, step: 0.5 },
                                      exposureMode: ['continuous', 'manual'] },
                        settings = { facingMode: 'user' }, told.length = 0, 0`);
        await running('width = 320, height = 180, mirrored = false');
        const can = 'return ("%g %g %s %s"):format(c.minExposure, c.maxExposure, c.canFocus, c.canMeter)';
        assert.equal(await lua(can), '-2 2 false true');
        const last = () => page.run('told.at(-1)?.advanced[0]');
        await lua('c.exposure = 1.5');
        await page.until('told', async () => (await last())?.exposureCompensation === 1.5);
        assert.equal(await lua('return c:focusAt(240, 45)'), 'true');
        await page.until('told where', async () => (await last()).pointsOfInterest.length === 1);
        const { exposureCompensation, focusMode, pointsOfInterest: [point] } = await last();
        assert.deepEqual([exposureCompensation, focusMode], [1.5, undefined]);
        assert.ok(Math.abs(point.x - 0.75) < 0.01 && Math.abs(point.y - 0.25) < 0.01, JSON.stringify(point));
        await lua('c.exposure = -9');
        await until('c.exposure == -2');
        // A computer's says nothing of where it looks: a point does nothing there.
        await lua('c.active = false');
        await untilLive(0);
        await page.run('settings = null, 0');
        await running('width = 320');
        assert.equal(await lua(can), '-2 2 false false');
        await lua('c.active = false');
        await untilLive(0);
        await page.run('abilities = null, 0');
        await running('width = 320');
        assert.equal(await lua(can), '0 0 false false');
    },

    async 'hidden it is off, and on again'() {
        await lua('setVisible(false)');
        await until('c.status == "off"');
        assert.equal(await live(), 0);
        await lua('setVisible(true)');
        await until('c.status == "running"');
        assert.equal(await live(), 1);
        await lua('c.active = false');
        await until('c.status == "off"');
        assert.equal(await live(), 0);
        await wait(200);
        assert.equal(isGreen((await page.colors([20, 100]))[0]), false);
    },

    async 'the app\'s own C++ sees its pictures, small ones, no more often than it wants, and as the camera does'() {
        // A read is a drawImage() into a canvas; each is noted. The picture gets a white square at its left.
        await page.run(`window.reads = [], window.square = false, (() => {
            const { drawImage } = OffscreenCanvasRenderingContext2D.prototype;
            OffscreenCanvasRenderingContext2D.prototype.drawImage = function(...given) {
                drawImage.apply(this, given);
                if (!(given[0] instanceof HTMLVideoElement)) return;
                const { width, height } = this.canvas;
                reads.push([width, height, performance.now()]);
                this.fillStyle = 'black';
                if (square) this.fillRect(0, 0, width, height);
                this.fillStyle = 'white';
                if (square) this.fillRect(width / 16, height / 9, width / 16, height / 9);
            };
        })(), 0`);
        await running('width = 320');
        await wait(300);
        assert.equal(await page.run('reads.length'), 0); // none without a listener
        await lua('c.frameListener = light.listener');
        await until('light.picture == "640 x 360"');
        await until('light.brightness > 0.3 and light.brightness < 0.8'); // Chrome's green
        await page.run('square = true, 0');
        await until('math.abs(light.brightness - 1 / 144) < 0.002');
        assert.equal(await lua('return ("%.3f %.3f"):format(light.spot.x, light.spot.y)'), '0.906 0.167'); // mirrored
        await lua('c.mirrored = false');
        await until('light.spot.x < 0.5');
        assert.equal(await lua('return ("%.3f"):format(light.spot.x)'), '0.094');
        await page.until('some more', () => page.run('reads.length >= 20'));
        const reads = await page.run('reads');
        assert.ok(reads.every(([width, height]) => width === 640 && height === 360));
        const each = (reads.at(-1)[2] - reads[0][2]) / (reads.length - 1);
        assert.ok(each > 1000 / 8 * 0.95, `one each ${each} ms`);
        await lua('c.active = false');
        await until('light.picture == ""');
        const after = await page.run('reads.length');
        await wait(300);
        assert.equal(await page.run('reads.length'), after);
        await lua('c.active = true');
        await until('light.picture == "640 x 360"');
        await lua('c.frameListener = nil');
        await until('light.picture == "" and c.status == "running"');
        await page.run('square = false, 0');
    },

    async 'nobody sees the page: off'() {
        await running('width = 320');
        await page.run(`Object.defineProperty(document, 'hidden', { value: true, configurable: true }),
                        document.dispatchEvent(new Event('visibilitychange')), 0`);
        assert.equal(await live(), 0); // at once: no frame would come
        await wait(200);
        assert.equal(await live(), 0);
        await page.run(`delete document.hidden, document.dispatchEvent(new Event('visibilitychange')), 0`);
        await untilLive(1);
        await until('c.status == "running" and c.videoWidth > 0');
    },

    async 'another resolution opens it again, once'() {
        await running('width = 320, resolution = { width = 640, height = 480 }, frameRate = 20');
        assert.equal(await lua('return c.videoWidth .. "x" .. c.videoHeight'), '640x480');
        const opened = await page.run('asked.length');
        assert.deepEqual(await page.run('(({ width, height, frameRate }) => [width, height, frameRate])(asked.at(-1))'),
                         [{ ideal: 640 }, { ideal: 480 }, { ideal: 20 }]);
        await lua('c.resolution = { width = 1920, height = 1080 }');
        await until('c.status == "running" and c.videoWidth == 1920 and c.videoHeight == 1080');
        assert.equal(await page.run('asked.length'), opened + 1);
        assert.equal(await live(), 1);
        await lua('c.resolution = { width = 99999, height = 10 }'); // a wish never keeps it from opening
        await until('c.status == "running"');
        await wait(300);
        assert.equal(await lua('return c.status .. #errors'), 'running0');
        assert.equal(await words(), 'starting running starting running starting running');
    },

    async 'several show one camera, and front and back are its words'() {
        const opened = await page.run('asked.length');
        await lua(`c = camera { "front", width = 200 } d = Camera { width = 200 } show(c, d)`);
        await until('c.status == "running" and d.status == "running"');
        assert.equal(await page.run('asked.length'), opened + 1);
        assert.equal(await live(), 1);
    },

    async 'a camera another app has is tried again'() {
        await page.run('refusal = "NotReadableError", 0');
        await camera('width = 320');
        await until('c.status == "busy"');
        await page.run('refusal = "", 0');
        await until('c.status == "running"');
        assert.equal(await words(), 'starting busy running');
        assert.equal(await lua('return #errors .. errors[1]'),
                     '1another app uses the camera, or it can\'t be read (as the test says)');
    },

    async 'other errors are told as what they are'() {
        for (const [name, status, message] of [
            ['NotFoundError', 'missing', 'there is no camera'],
            ['OverconstrainedError', 'missing', 'the camera isn\'t there any more'],
            ['NotAllowedError', 'denied', 'the browser doesn\'t allow the camera'],
            ['AbortError', 'error', 'the camera failed'],
        ]) {
            await page.run(`refusal = "${name}", 0`);
            await camera('width = 320');
            await until(`c.status == "${status}"`);
            assert.equal(await lua('return #errors .. errors[1]'), `1${message} (as the test says)`);
        }
        await page.run('refusal = "", 0');
    },

    async 'a camera the browser ends is missing, and comes back'() {
        await running('width = 320');
        await page.run('tracks.at(-1).stop(), tracks.at(-1).dispatchEvent(new Event("ended")), 0');
        await until('c.status == "missing"');
        assert.equal(await lua('return errors[1]'), 'the camera was unplugged');
        await until('c.status == "running"');
        assert.equal(await live(), 1);
    },

    async 'a lost WebGL context takes its picture, and the next one brings it back'() {
        await running('width = 320');
        await page.run(`(async () => {
            const lose = GL.currentContext.GLctx.getExtension('WEBGL_lose_context');
            lose.loseContext();
            await new Promise((done) => setTimeout(done, 200));
            lose.restoreContext();
        })()`);
        await page.until('its picture', async () => isGreen((await page.colors([20, 100]))[0]));
    },

    async 'without requestVideoFrameCallback (older browsers) its picture moves too'() {
        await lua('c.active = false');
        await untilLive(0);
        await page.run(`window.kept = HTMLVideoElement.prototype.requestVideoFrameCallback,
                        delete HTMLVideoElement.prototype.requestVideoFrameCallback, 0`);
        await running('width = 320');
        const uploads = await page.run('uploads');
        await page.until('more pictures', async () => await page.run('uploads') > uploads + 5);
        await page.run('HTMLVideoElement.prototype.requestVideoFrameCallback = kept, 0');
    },

    async 'the permission taken back is a denial, and given again it goes on'() {
        await running('width = 320');
        await permission('denied');
        await until('c.status == "denied"');
        await wait(500);
        assert.equal(await live(), 0);
        assert.equal(await lua('return #errors'), '1');
        await permission('granted');
        await until('c.status == "running"');
    },

    async 'an app that quits turns it off'() { // the last one: there is no app after it
        assert.equal(await live(), 1);
        await lua('quit()');
        await untilLive(0);
        await wait(100); // what its end left for later
    },
};

/** The first time, with nothing said about the permission: the browser asks. */
const firstTime = {
    async 'while the browser asks it waits, and a page left meanwhile turns nothing on'() {
        // The answer comes when the test says so: a headless Chrome shows no question.
        await page.run(`(() => {
            const { getUserMedia } = MediaDevices.prototype;
            MediaDevices.prototype.getUserMedia = async function(wished) {
                if (!window.answersAtOnce) await new Promise((done) => { window.answer = done; });
                return getUserMedia.call(this, wished);
            };
        })()`);
        await until('changes > 0');
        const listed = await lua('return list()');
        assert.equal(listed, 'default|Camera 1|unknown|0');
        await camera('"back", width = 320');
        await until('c.status == "asking"');
        await wait(11000); // longer than a camera has for its first picture
        assert.equal(await lua('return c.status .. #errors'), 'asking0');
        assert.equal(await lua('return c.currentDevice'), 'default');
        await lua('setVisible(false)');
        await until('c.status == "off"');
        await permission('granted');
        await page.run('answer(), 0');
        await page.until('the answer', () => page.run('tracks.length === 1'));
        await page.until('off again', async () => await live() === 0);
        await page.until('names', async () => /fake_device_0/.test(await lua('return list()')));
    },

    async 'allowed it goes on with the camera it turned out to be, asked for once'() {
        await permission('prompt');
        await page.until('no names', async () => await lua('return list()') === 'default|Camera 1|unknown|0');
        await page.run('asked.length = 0, window.answer = null, 0');
        await camera('"back", width = 320');
        await lua('setVisible(true)');
        await until('c.status == "asking"');
        await page.until('the question', () => page.run('!!answer'));
        await permission('granted');
        await wait(300); // the list isn't told yet: the camera would be opened again for it
        assert.equal(await lua('return list()'), 'default|Camera 1|unknown|0');
        await page.run('answer(), 0');
        await until('c.status == "running" and c.currentDevice == cameras()[1].id');
        await until('#cameras() == 2 and c.currentDevice ~= "default"');
        await wait(500);
        assert.deepEqual(await page.run('asked.map(({ facingMode }) => facingMode)'), [{ ideal: 'environment' }]);
        assert.equal(await words(), 'asking starting running');
    },

    async 'one is chosen by its id, and two are on at once'() {
        await page.run('window.answersAtOnce = true, 0');
        await lua(`c = camera { cameras()[2].id, width = 200 } d = Camera { cameras()[1].id, width = 200 } show(c, d)`);
        await until('c.status == "running" and d.status == "running"');
        assert.equal(await lua('return c.currentDevice == cameras()[2].id and d.currentDevice == cameras()[1].id'),
                     'true');
        assert.equal(await live(), 2);
        console.log(`        two cameras: ${(await lua('return list()')).replaceAll('\n', ', ')}`);
    },
};

const insecure = {
    async 'over http the camera says that it needs https'() {
        assert.equal(await page.run('isSecureContext'), false);
        await camera('width = 320');
        await until('c.status == "error"');
        assert.equal(await lua('return errors[1]'),
                     'a browser gives a page the camera only over https, or from localhost');
        assert.equal(await lua('return #cameras() .. tostring(select(2, cameras()))'), '0true');
    },
};

let failures = 0;
const runAll = async (all, url, options) => {
    page = await openPage(chrome, `${url}/index.html`, { before, gpu: process.argv.includes('--gpu'), ...options });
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
        const exceptions = page.console.filter((line) => /^exception: |GL_INVALID|INVALID_OPERATION/.test(line));
        if (exceptions.length) {
            ++failures;
            console.log(`FAILED  the page's console:\n${exceptions.join('\n')}`);
        }
    } finally {
        await page.close();
    }
};
try {
    await runAll(checks, site.url);
    await runAll(firstTime, site.url, { cameras: 2 });
    await runAll(insecure, site.url.replace('127.0.0.1', 'camera.test'),
                 { args: ['--host-resolver-rules=MAP camera.test 127.0.0.1'] });
} finally {
    site.close();
}
console.log(failures ? `${failures} failed` : 'all passed');
process.exitCode = failures ? 1 : 0;
