// saveToGallery() in a real browser (web.gallery, tests/web/CMakeLists.txt), which has no gallery: each check looks at
// what the app is told and at the download, which the page keeps instead. The camera is the one Chrome makes up.
//   node run.mjs <the app's folder>
// Exits with 77 (skipped) without a Chrome.
import assert from 'node:assert/strict';
import { findChrome, openPage, serve } from '../browser.mjs';

const chrome = findChrome();
if (!chrome) {
    console.log('skipped: no Chrome (set CHROME to its program)');
    process.exit(77);
}

const before = `
    window.downloads = [];
    HTMLAnchorElement.prototype.click = function() {
        const { download: name } = this;
        downloads.push(fetch(this.href).then((answer) => answer.blob()).then(async (blob) =>
            ({ name, bytes: [...new Uint8Array(await blob.slice(0, 8).arrayBuffer())], size: blob.size,
               start: new TextDecoder('latin1').decode(await blob.slice(0, 300).arrayBuffer()) })));
    };`;
const site = await serve([process.argv[2]]);
const page = await openPage(chrome, `${site.url}/index.html`, { before });
const lua = (code) => page.lua(code);
const until = (condition) =>
    page.until(condition, async () => await lua(`return not not (${condition})`) === 'true', 20000);
const downloads = () => page.run('downloads.length');
const newest = () => page.run('downloads.at(-1)');
/** What the app is told, once it is. */
const told = async () => {
    await until('item or failed');
    assert.equal(await lua('return failed'), 'nil');
    const [path, name, album] = (await lua('return table.concat({ item.path, item.name, item.album }, "|")')).split('|');
    return { path, name, album };
};

/** When a photo was taken, by the EXIF data at its file's start: the local time, then its offset from UTC. */
const takenAt = (start) => {
    const [, day, time] = start.match(/(\d{4}:\d\d:\d\d) (\d\d:\d\d:\d\d)\0/);
    const [offset] = start.match(/[+-]\d\d:\d\d(?=\0)/);
    return Date.parse(`${day.replaceAll(':', '-')}T${time}${offset}`);
};
let photoTaken = 0;

const checks = {
    async 'a photo is a download, named by the date'() {
        await page.send('Browser.setPermission',
            { origin: site.url, permission: { name: 'camera' }, setting: 'granted' });
        await until('c.status == "running"');
        const before = Date.now();
        await lua('c:capture():next(function(photo) taken = photo save(photo) end)');
        const { path, name, album } = await told();
        assert.match(name, /^IMG_\d{8}_\d{6}\.jpg$/);
        assert.deepEqual([path, album], [name, '']);
        const file = await newest();
        assert.equal(file.name, name);
        assert.deepEqual(file.bytes.slice(0, 2), [0xFF, 0xD8]);
        assert(file.start.includes('Exif\0\0'));
        photoTaken = takenAt(file.start);
        assert(photoTaken > before - 1000 && photoTaken <= Date.now(), `taken ${new Date(photoTaken)}`);
        assert.equal(await downloads(), 1);
    },

    async 'and with a name and a format'() {
        await lua('save(taken, { name = "Кіт 🐈", format = "png", album = "Pets" })');
        assert.deepEqual(await told(), { path: 'Кіт 🐈.png', name: 'Кіт 🐈.png', album: '' });
        const file = await newest();
        assert.equal(file.name, 'Кіт 🐈.png');
        assert.equal(String.fromCharCode(...file.bytes.slice(1, 4)), 'PNG');
        assert(file.start.includes('eXIf'));
        assert.equal(takenAt(file.start), photoTaken);
    },

    async 'a photo released while it is saved is a download, and none after'() {
        const count = await downloads();
        await lua('save(taken) taken:release()');
        await told();
        assert.equal(await downloads(), count + 1);
        assert.deepEqual((await newest()).bytes.slice(0, 2), [0xFF, 0xD8]);
        await lua('save(taken)');
        await until('failed');
        assert.equal(await lua('return failed'), 'Picture:encode: the picture was released');
        assert.equal(await downloads(), count + 1);
    },

    async 'a file of the page is a download of all its bytes'() {
        const size = (3 << 20) + 5;
        await lua(`local file = assert(io.open("/clip.mp4", "wb")) file:write(("clip"):rep(${size >> 2}), "!") file:close()`);
        await lua('save("/clip.mp4", { name = "mine", move = true })');
        assert.equal((await told()).name, 'mine.mp4');
        const file = await newest();
        assert.deepEqual([file.name, file.size], ['mine.mp4', size]);
        assert.equal(String.fromCharCode(...file.bytes), 'clipclip');
        assert.equal(await lua('return io.open("/clip.mp4")'), 'nil');
    },

    async 'a recording was downloaded already, and is not again'() {
        const count = await downloads();
        await lua(`failed, item = nil, nil
                   c:record("holiday.mp4"):next(function(video) save(video, { move = true }) end,
                                                function(problem) failed = tostring(problem) end)`);
        await until('failed or c.recordedTime > 1');
        await lua('c:stopRecording()');
        assert.deepEqual(await told(), { path: 'holiday.mp4', name: 'holiday.mp4', album: '' });
        assert.equal(await downloads(), count + 1);
    },

    async 'a file that is not there fails'() {
        await lua('save("/nothing.mp4", { name = "nothing" })');
        await until('failed');
        assert.equal(await lua('return failed'), 'can\'t save \'nothing.mp4\' to the gallery: there is no such file');
    },
};

let failures = 0;
try {
    await page.until('the app to start', () => lua('return 1').catch(() => false), 60000);
    for (const [name, check] of Object.entries(checks)) {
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
console.log(failures ? `${failures} failed` : 'all passed');
process.exitCode = failures ? 1 : 0;
