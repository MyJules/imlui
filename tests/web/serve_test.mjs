// The server the browser tests load a page from (serve() in browser.mjs), without a browser: what each kind of file is
// served as. Chrome refuses a stylesheet or a module of another type.
//   node serve_test.mjs
import assert from 'node:assert/strict';
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { serve } from './browser.mjs';

const folder = mkdtempSync(join(tmpdir(), 'imlui-serve-test-'));
const site = await serve([folder]);
try {
    const types = {
        'index.html': 'text/html', 'index.js': 'text/javascript', 'index.wasm': 'application/wasm',
        'page.css': 'text/css', 'data.json': 'application/json', 'manifest.webmanifest': 'application/manifest+json',
        'icon.svg': 'image/svg+xml', 'icon.png': 'image/png', 'photo.jpg': 'image/jpeg', 'favicon.ico': 'image/x-icon',
        'font.woff2': 'font/woff2', 'clip.mp4': 'video/mp4', 'imlui.pak': 'application/octet-stream',
    };
    for (const [name, type] of Object.entries(types)) {
        writeFileSync(join(folder, name), name);
        const answer = await fetch(`${site.url}/${name}`);
        assert.equal(answer.headers.get('content-type'), type, name);
        assert.equal(await answer.text(), name);
    }
    console.log('ok: each file has its type');
} finally {
    site.close();
    rmSync(folder, { recursive: true, force: true });
}
