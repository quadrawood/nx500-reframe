'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

function element(tag = '') {
    return {
        tag, children: [], classList: { toggle() {} },
        append(...children) { this.children.push(...children); },
        replaceChildren() { this.children = []; },
    };
}

const nodes = new Map();
const files = ['SAM_1234.JPG', 'SAM_1235.SRW', 'SAM_1236.MP4'];
const dcim = { items: [{name: '101PHOTO', bytes: 0}], next: -1 };
const folder = { items: files.map((name) => ({name, bytes: 123})), next: -1 };
const document = {
    createElement: element,
    getElementById(id) {
        if (!nodes.has(id)) nodes.set(id, element());
        return nodes.get(id);
    },
};

async function run() {
    const context = vm.createContext({
        document, URLSearchParams, encodeURIComponent,
        location: {search: '?view=media'},
        async fetch(url) {
            assert(url.startsWith('/api/v1/gallery/list?'));
            return {ok: true, async json() { return url.includes('101PHOTO') ? folder : dcim; }};
        },
    });
    const source = fs.readFileSync(path.join(__dirname, 'firmware-files/wireless/web/app.js'), 'utf8');
    vm.runInContext(source, context);
    await vm.runInContext('landingReady()', context);
    await new Promise(setImmediate);
    const cards = nodes.get('cards');
    assert.equal(cards.children[0].children[0].textContent, '101PHOTO');
    await cards.children[0].children[0].onclick();
    const downloads = cards.children.map((card) => card.children.find((child) => child.download));
    assert.deepEqual(downloads.map((link) => link.download), files);
    assert.deepEqual(downloads.map((link) => link.href), files.map((name) => `/file?f=101PHOTO%2F${name}`));
    assert.equal(nodes.get('more').hidden, true);
    console.log('PASS browser album handoff and original JPG, SRW and MP4 download links');
}

run().catch((error) => { console.error(error); process.exitCode = 1; });
