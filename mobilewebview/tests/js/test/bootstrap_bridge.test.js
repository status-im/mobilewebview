'use strict';

const { describe, it, afterEach } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('fs');
const path = require('path');
const { JSDOM } = require('jsdom');

const SOURCE = fs
  .readFileSync(path.resolve(__dirname, '../../../src/js/bootstrap_bridge.js'), 'utf8')
  .replace('%INVOKE_KEY%', 'key-1');

const PAGE = '<!doctype html><html><body><iframe srcdoc="frame"></iframe></body></html>';

describe('bootstrap_bridge', () => {
  let dom;

  function open(url = 'https://dapp.invalid/page') {
    dom = new JSDOM(PAGE, { url, runScripts: 'outside-only' });
    // The script logs; keep it out of the test output.
    dom.window.console.log = () => {};
    return dom.window;
  }

  function dispatch(win, type, detail) {
    win.document.dispatchEvent(new win.CustomEvent(type, { detail }));
  }

  afterEach(() => dom.window.close());

  it('sends requests of the page to a message handler', () => {
    // WKWebView and WebKitGTK have it from the start.
    const win = open();
    const sent = [];
    win.webkit = { messageHandlers: { qtbridge: { postMessage: (message) => sent.push(message) } } };
    win.eval(SOURCE);

    dispatch(win, '__sq_req__', '{"type":1}');

    assert.deepEqual(sent, [
      'https://dapp.invalid\nmain\n' + JSON.stringify({ invokeKey: 'key-1', data: '{"type":1}' }),
    ]);
  });

  it('keeps what the page sends until a bound function works', async () => {
    // WebView2 adds the function to a running world and drops calls made while it does.
    const win = open();
    const sent = [];
    win.eval(SOURCE);
    dispatch(win, '__mwv_download__', 'first');
    dispatch(win, '__mwv_download__', 'second');

    win.qtbridge = (message) => sent.push(message);
    assert.deepEqual(sent, []);
    await Promise.resolve();
    dispatch(win, '__mwv_download__', 'third');

    assert.deepEqual(sent.map((message) => message.split('\n')[2]), ['first', 'second', 'third']);
  });

  it('forwards an inline download as the page wrote it', () => {
    const win = open('https://dapp.invalid:8443/');
    const sent = [];
    win.qtbridge = (message) => sent.push(message);
    win.eval(SOURCE);

    dispatch(win, '__mwv_download__', '{"mwvDownload":true}');

    assert.deepEqual(sent, ['https://dapp.invalid:8443\nmain\n{"mwvDownload":true}']);
  });

  it('tells a frame from the page', () => {
    const win = open();
    const frame = win.frames[0];
    const sent = [];
    frame.console.log = () => {};
    frame.qtbridge = (message) => sent.push(message);
    frame.eval(SOURCE);

    dispatch(frame, '__sq_req__', 'x');

    assert.equal(sent.length, 1);
    assert.equal(sent[0].split('\n')[1], 'sub');
  });

  it('names the origin of the document, not of its address', () => {
    const win = open();
    const sent = [];
    win.qtbridge = (message) => sent.push(message);
    // What a sandboxed document has.
    Object.defineProperty(win, 'origin', { value: 'null' });
    win.eval(SOURCE);

    dispatch(win, '__sq_req__', 'x');

    assert.equal(sent[0].split('\n')[0], 'null');
  });

  it('sends nothing but text', () => {
    const win = open();
    const sent = [];
    const errors = [];
    win.console.error = (...args) => errors.push(args);
    win.qtbridge = (message) => sent.push(message);
    win.eval(SOURCE);

    dispatch(win, '__sq_req__', { type: 1 });
    dispatch(win, '__mwv_download__', undefined);

    assert.deepEqual(sent, []);
    assert.equal(errors.length, 2);
  });

  it('marks the page once it listens', () => {
    const win = open();
    win.eval(SOURCE);
    assert.equal(win.document.documentElement.dataset.sqBridgeReady, '1');
  });

  it('marks a page whose root element comes later', async () => {
    const win = open();
    const root = win.document.documentElement;
    root.remove();
    win.eval(SOURCE);

    win.document.appendChild(root);
    await new Promise((resolve) => setTimeout(resolve, 0));

    assert.equal(root.dataset.sqBridgeReady, '1');
  });
});
