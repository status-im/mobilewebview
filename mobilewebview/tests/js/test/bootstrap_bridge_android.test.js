'use strict';

const { describe, it } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('fs');
const path = require('path');
const { JSDOM } = require('jsdom');

const SOURCE = fs.readFileSync(
  path.resolve(__dirname, '../../../src/js/bootstrap_bridge_android.js'), 'utf8');

// Runs the script in a page the way the backend injects it: with the key and the
// host's list, null without one. Returns what the native side was sent.
function runInPage(url, origins, prepare) {
  const { window } = new JSDOM('<!doctype html>', { url, runScripts: 'outside-only' });
  const sent = [];
  window.NativeBridge = { postMessage: (packet) => sent.push(JSON.parse(packet)) };
  if (prepare) prepare(window);
  window.eval(SOURCE.replace('%INVOKE_KEY%', 'key').replace('%ORIGINS%', JSON.stringify(origins)));
  window.document.dispatchEvent(new window.CustomEvent('__sq_req__', { detail: 'call' }));
  return { sent, ready: window.document.documentElement.dataset.sqBridgeReady === '1' };
}

const HEARD = { sent: [{ invokeKey: 'key', data: 'call' }], ready: true };
const NO_BRIDGE = { sent: [], ready: false };

describe('bootstrap_bridge_android', () => {
  it('gives the bridge to every page without a list', () => {
    assert.deepEqual(runInPage('https://any.example/', null), HEARD);
  });

  it('gives the bridge only to the listed origins', () => {
    const origins = ['https://listed.example', 'http://127.0.0.1:8080'];
    for (const url of ['https://listed.example/page?x=1#y', 'http://127.0.0.1:8080/']) {
      assert.deepEqual(runInPage(url, origins), HEARD, url);
    }
    for (const url of ['https://other.example/', 'http://listed.example/', 'https://listed.example:8443/',
                       'https://listed.example.other.example/', 'https://sub.listed.example/',
                       'http://127.0.0.1/', 'about:blank']) {
      assert.deepEqual(runInPage(url, origins), NO_BRIDGE, url);
    }
    assert.deepEqual(runInPage('https://listed.example/', []), NO_BRIDGE);
  });

  it('reads * as any run of characters', () => {
    const cases = [
      ['https://*.listed.example', 'https://a.listed.example/', HEARD],
      ['https://*.listed.example', 'https://a.b.listed.example/', HEARD],
      ['https://*.listed.example', 'https://listed.example/', NO_BRIDGE],
      ['https://*.listed.example', 'https://a.listed.example.other/', NO_BRIDGE],
      ['*.listed.example', 'http://a.listed.example/', HEARD],
      ['*://listed.example', 'http://listed.example/', HEARD],
      ['http://127.0.0.1:*', 'http://127.0.0.1:8080/', HEARD],
      ['https://*a*b.example', 'https://xaxaxb.example/', HEARD],
      ['https://*a*b.example', 'https://xbxbxa.example/', NO_BRIDGE],
    ];
    for (const [pattern, url, expected] of cases) {
      assert.deepEqual(runInPage(url, [pattern]), expected, `${pattern} ${url}`);
    }
  });

  it('knows a page outside the web by its scheme', () => {
    const origins = ['file://', 'myapp://ui', 'myapp://'];
    assert.deepEqual(runInPage('file:///tmp/page.html', origins), HEARD);
    assert.deepEqual(runInPage('myapp://ui/page.html', origins), HEARD);
    for (const url of ['file:///tmp/page.html', 'myapp://ui/page.html', 'about:blank']) {
      assert.deepEqual(runInPage(url, ['https://listed.example']), NO_BRIDGE, url);
    }
  });

  it('knows a page made by another by its maker', () => {
    const origins = ['https://listed.example'];
    assert.deepEqual(runInPage('blob:https://listed.example/9c4a', origins), HEARD);
    for (const url of ['blob:https://other.example/9c4a', 'blob:null/9c4a']) {
      assert.deepEqual(runInPage(url, origins), NO_BRIDGE, url);
    }
  });

  it('keeps a page out even when the page has replaced the built-in functions', () => {
    const replaceBuiltIns = (window) => {
      window.eval(`
        for (const type of [String, Array, RegExp, Object, Function]) {
          for (const name of Object.getOwnPropertyNames(type.prototype)) {
            const { value, writable } = Object.getOwnPropertyDescriptor(type.prototype, name);
            if (typeof value === 'function' && writable && name !== 'constructor') {
              type.prototype[name] = () => true;
            }
          }
        }
        window.origin = 'https://listed.example';
      `);
    };
    assert.deepEqual(runInPage('https://listed.example/', ['https://listed.example'], replaceBuiltIns), HEARD);
    assert.deepEqual(runInPage('https://other.example/', ['https://listed.example'], replaceBuiltIns), NO_BRIDGE);
  });
});
