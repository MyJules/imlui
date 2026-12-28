// The Microphone element in a real browser (web.audio, tests/web/CMakeLists.txt), with the microphones Chrome makes up
// (a short beep, twice a second): each check looks at the element's properties, at what the page asked the browser for,
// and at the samples a recorder in C++ gets. Nothing is heard: the page plays silence, and Chrome is muted.
//   node run.mjs <the app's folder>
// Exits with 77 (skipped) without a Chrome.
import assert from 'node:assert/strict';
import { findChrome, openPage, serve, wait } from '../browser.mjs';

const chrome = findChrome();
if (!chrome) {
    console.log('skipped: no Chrome (set CHROME to its program)');
    process.exit(77);
}

const site = await serve([process.argv[2]]);

// What the page asks for and what it got. `refusal`: a name of an error, for the next ones instead of a microphone.
// `heard`: whether anything but silence was ever sent to the speakers. `question`: a promise the next answers wait for.
const before = `
    window.asked = [];
    window.tracks = [];
    window.contexts = [];
    window.refusal = '';
    window.question = null;
    if (navigator.mediaDevices) {
        const { getUserMedia } = MediaDevices.prototype;
        MediaDevices.prototype.getUserMedia = async function(wished) {
            asked.push(wished.audio);
            await question;
            if (refusal) throw new DOMException('as the test says', refusal);
            const stream = await getUserMedia.call(this, wished);
            tracks.push(...stream.getTracks());
            return stream;
        };
    }
    window.AudioContext = class extends AudioContext {
        constructor(...given) { super(...given); contexts.push(this); }
    };
    window.live = () => tracks.filter(({ readyState }) => readyState === 'live').length;
    window.contextsOpen = () => contexts.filter(({ state }) => state !== 'closed').length;
    window.heard = false;
    const { connect } = AudioNode.prototype;
    AudioNode.prototype.connect = function(to, ...rest) {
        if (to instanceof AudioDestinationNode) {
            const listener = new AnalyserNode(this.context);
            connect.call(this, listener);
            const samples = new Float32Array(listener.fftSize);
            const look = () => {
                listener.getFloatTimeDomainData(samples);
                heard ||= samples.some((sample) => sample !== 0);
                if (this.context.state !== 'closed') setTimeout(look, 20);
            };
            look();
        }
        return connect.call(this, to, ...rest);
    };`;

let page;
const lua = (code) => page.lua(code);
const until = (condition, ms) =>
    page.until(condition, async () => await lua(`return ${condition}`) === 'true', ms).catch(async (error) => {
        error.message += `\n${await lua('return m and m.status .. ": " .. table.concat(words, " ") .. " | " .. ' +
                                        'table.concat(errors, " | ")')}`;
        throw error;
    });
const live = () => page.run('live()');
const untilLive = (count) => page.until(`${count} live`, async () => await live() === count);
/** The page's permission for the microphone, as its user or the browser's settings give it. */
const permission = (setting) => page.send('Browser.setPermission',
    { origin: site.url, permission: { name: 'microphone' }, setting });
/** Shows `Microphone { <props> }` as `m`; its words and errors from then on. */
const microphone = (props = '') => lua(`m = microphone { ${props} } show(m)`);
const running = async (props) => {
    await microphone(props);
    await until('m.status == "running"');
};
const words = () => lua('return table.concat(words, " ")');
/** What the C++ recorder got since the last time. */
const take = async () => {
    const text = await lua('return recorder:take()');
    const [first, frames, time, behind, missing, peak] = text.split(' ').map(Number);
    return { text, first, frames, time, behind, missing, peak };
};

const checks = {
    async 'before it is allowed there is one without a name, and a refusal is told once'() {
        await until('changes > 0');
        assert.equal(await lua('return list()'), 'default|Microphone 1|default');
        await permission('denied');
        await microphone();
        await until('m.status == "denied"');
        await wait(300);
        assert.equal(await lua('return #errors .. errors[1]'),
                     '1the browser doesn\'t allow the microphone (blocked in its settings)');
        assert.equal(await page.run('asked.length'), 0);
        await lua('show()');
        await until('m.status == "off"');
    },

    async 'allowed they have names, and are Chrome\'s made-up ones'() {
        await permission('granted'); // which tells their names without one being opened
        const named = await page.until('names', async () => (await lua('return list()')).match(/Fake/) &&
                                                             lua('return list()'));
        for (const line of named.split('\n')) assert.match(line, /^[0-9a-f]+\|Fake|^default\|Fake/, named);
        assert.equal(named.match(/\|default/g).length, 1, named);
        console.log(`        ${named.replaceAll('\n', ', ')}`);
    },

    async 'its sound waits for the page\'s first click, as all sound does'() {
        await microphone();
        await untilLive(1);
        await until('m.status == "starting"');
        await wait(500);
        const state = await page.run('contexts.at(-1).state');
        console.log(`        without a click its AudioContext is ${state}`);
        await page.click(400, 500);
        await until('m.status == "running"');
        assert.equal(await lua('for _, d in ipairs(microphones()) do ' +
                               'if d.id == m.currentDevice then return d.default end end'), 'true');
        assert.deepEqual(await page.run('asked'),
                         [{ echoCancellation: false, noiseSuppression: false, autoGainControl: false }]);
    },

    async 'its level goes up with a beep and down after it'() {
        await until('m.level > 0.6');
        const top = Number(await lua('return m.level'));
        await until(`m.level < ${top - 0.1}`);
        await until(`m.level >= ${top - 0.05}`);
    },

    async 'a recorder gets every sample, with its time'() {
        const opened = await page.run('asked.length');
        await lua('recorder:start(m.currentDevice)');
        assert.equal(await page.run('asked.length'), opened); // the one that is on
        await wait(1000);
        const one = await take();
        await wait(3000);
        const two = await take();
        console.log(`        ${one.text} / ${two.text}`);
        assert.equal(one.first, 0);
        assert.equal(two.first, one.frames);
        assert.equal(one.missing + two.missing, 0);
        assert.ok(Math.abs(two.frames / 48000 - 3) < 0.3, two.text);
        assert.ok(two.peak > 0.05, two.text);
        assert.ok(two.behind >= -0.001 && two.behind < 0.2, two.text);
        assert.ok(Math.abs(two.time - one.time - one.frames / 48000) < 0.02, `${one.text} / ${two.text}`);
        await lua('recorder:stop()');
        while ((await take()).frames > 0);
        assert.equal((await take()).text, 'the microphone was turned off');
        assert.equal(await lua('return m.status'), 'running');
    },

    async 'nothing of it is played'() {
        assert.equal(await page.run('heard'), false);
    },

    async 'hidden it is off, and on again'() {
        await lua('setVisible(false)');
        await until('m.status == "off"');
        assert.equal(await live(), 0);
        await page.until('its context closed', async () => await page.run('contextsOpen()') === 0);
        await lua('setVisible(true)');
        await until('m.status == "running"');
        assert.equal(await live(), 1);
        await lua('m.active = false');
        await until('m.status == "off"');
        assert.equal(await live(), 0);
    },

    async 'nobody sees the page: off'() {
        await running();
        await page.run(`Object.defineProperty(document, 'hidden', { value: true, configurable: true }),
                        document.dispatchEvent(new Event('visibilitychange')), 0`);
        assert.equal(await live(), 0); // at once: no frame would come
        await wait(200);
        assert.equal(await live(), 0);
        await page.run(`delete document.hidden, document.dispatchEvent(new Event('visibilitychange')), 0`);
        await untilLive(1);
        await until('m.status == "running"');
    },

    async 'one is chosen by its id'() {
        await running('microphones()[#microphones()].id');
        assert.equal(await lua('return m.currentDevice == microphones()[#microphones()].id'), 'true');
        assert.equal(await page.run('asked.at(-1).deviceId.exact'), await lua('return m.currentDevice'));
        await microphone('"nothing"');
        await until('m.status == "missing"');
        assert.equal(await lua('return errors[1]'), 'there is no microphone \'nothing\'');
        await untilLive(0);
    },

    async 'one another app has is tried again'() {
        await page.run('refusal = "NotReadableError", 0');
        await microphone();
        await until('m.status == "busy"');
        await page.run('refusal = "", 0');
        await until('m.status == "running"');
        assert.equal(await words(), 'starting busy running');
        assert.equal(await lua('return #errors .. errors[1]'),
                     '1another app uses the microphone, or it can\'t be read (as the test says)');
    },

    async 'other errors are told as what they are'() {
        for (const [name, status, message] of [
            ['NotFoundError', 'missing', 'there is no microphone'],
            ['OverconstrainedError', 'missing', 'the microphone isn\'t there any more'],
            ['NotAllowedError', 'denied', 'the browser doesn\'t allow the microphone'],
            ['AbortError', 'error', 'the microphone failed'],
        ]) {
            await page.run(`refusal = "${name}", 0`);
            await microphone();
            await until(`m.status == "${status}"`);
            assert.equal(await lua('return #errors .. errors[1]'), `1${message} (as the test says)`);
        }
        await page.run('refusal = "", 0');
    },

    async 'one the browser ends is missing, and comes back'() {
        await running();
        await page.run('tracks.at(-1).stop(), tracks.at(-1).dispatchEvent(new Event("ended")), 0');
        await until('m.status == "missing"');
        assert.equal(await lua('return errors[1]'), 'the microphone was unplugged');
        await until('m.status == "running"');
        assert.equal(await live(), 1);
    },

    async 'the permission taken back is a denial, and given again it goes on'() {
        await running();
        await permission('denied');
        await until('m.status == "denied"');
        await wait(500);
        assert.equal(await live(), 0);
        assert.equal(await lua('return #errors'), '1');
        await permission('granted');
        await until('m.status == "running"');
    },

    async 'while the browser asks it waits, and one left meanwhile turns nothing on'() {
        await lua('m.active = false');
        await permission('prompt');
        await page.until('no names', async () => await lua('return list()') === 'default|Microphone 1|default');
        await page.run('asked.length = 0, tracks.length = 0, question = new Promise((done) => { window.answer = done; }), 0');
        await microphone();
        await until('m.status == "asking"');
        await wait(500);
        assert.equal(await lua('return m.currentDevice .. #errors'), 'default0');
        await lua('setVisible(false)');
        await until('m.status == "off"');
        await permission('granted'); // Chrome's own answer; the page's comes now
        await page.run('answer(), 0');
        await page.until('the answer', () => page.run('tracks.length === 1'));
        await untilLive(0);
        await page.until('names', async () => /Fake/.test(await lua('return list()')));
        await lua('setVisible(true)');
        await until('m.status == "running"');
    },

    async 'allowed it goes on as the one it turned out to be, asked for once'() {
        await lua('m.active = false');
        await permission('prompt');
        await page.until('no names', async () => await lua('return list()') === 'default|Microphone 1|default');
        await page.run('asked.length = 0, question = new Promise((done) => { window.answer = done; }), 0');
        await microphone();
        await until('m.status == "asking"');
        await permission('granted');
        await page.run('answer(), 0');
        await until('m.status == "running"');
        await wait(500);
        assert.equal(await page.run('asked.length'), 1);
        assert.equal(await words(), 'asking starting running');
        assert.equal(await lua('for _, d in ipairs(microphones()) do ' +
                               'if d.id == m.currentDevice then return d.name end end').then((n) => /^Fake/.test(n)), true);
    },

    async 'an app that quits turns it off'() { // the last one: there is no app after it
        assert.equal(await live(), 1);
        assert.equal(await page.run('heard'), false);
        await lua('quit()');
        await untilLive(0);
        await wait(100); // what its end left for later
    },
};

const insecure = {
    async 'over http the microphone says that it needs https'() {
        assert.equal(await page.run('isSecureContext'), false);
        await microphone();
        await until('m.status == "error"');
        assert.equal(await lua('return errors[1]'),
                     'a browser gives a page the microphone only over https, or from localhost');
        assert.equal(await lua('return #microphones() .. tostring(select(2, microphones()))'), '0true');
    },
};

let failures = 0;
const runAll = async (all, url, options) => {
    page = await openPage(chrome, `${url}/index.html`, { before, ...options });
    try {
        await page.until('the app to start', () => lua('return 1').catch(() => false), 60000);
        for (const [name, check] of Object.entries(all)) {
            try {
                await check();
                console.log(`ok      ${name}`);
            } catch (error) {
                ++failures;
                console.log(`FAILED  ${name}\n${error.stack}`);
                // Never a microphone that Chrome didn't make up.
                if (name.startsWith('allowed they have names')) break;
            }
        }
        const exceptions = page.console.filter((line) => /^exception: /.test(line));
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
    await runAll(insecure, site.url.replace('127.0.0.1', 'microphone.test'),
                 { args: ['--host-resolver-rules=MAP microphone.test 127.0.0.1'] });
} finally {
    site.close();
}
console.log(failures ? `${failures} failed` : 'all passed');
process.exitCode = failures ? 1 : 0;
