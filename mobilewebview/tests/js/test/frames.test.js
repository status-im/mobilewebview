'use strict';

// An Android WebView runs the library's scripts in the frames of a page as well.

const { describe, it } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('fs');
const path = require('path');
const { JSDOM } = require('jsdom');

function source(name) {
  return fs.readFileSync(path.resolve(__dirname, '../../../src/js', name), 'utf8')
    .replaceAll('%NS%', 'qt')
    .replaceAll('%INVOKE_KEY%', 'key')
    .replaceAll('%ORIGINS%', 'null')
    .replaceAll('%MAX_INLINE_BYTES%', '64');
}

// Runs the scripts in a page and in the frame inside it. Each one has the messages it sent.
function openPageWithFrame(...names) {
  const { window } = new JSDOM('<!doctype html><iframe></iframe>', {
    url: 'https://page.example/',
    runScripts: 'outside-only',
  });
  const run = (target) => {
    const sent = [];
    target.NativeBridge = { postMessage: (message) => sent.push(message) };
    names.forEach((name) => target.eval(source(name)));
    return { window: target, sent };
  };
  return { page: run(window), frame: run(window.document.querySelector('iframe').contentWindow) };
}

describe('in a frame', () => {
  it('there is no bridge', () => {
    const { page, frame } = openPageWithFrame('bootstrap_page.js', 'bootstrap_bridge_android.js');
    for (const { window } of [page, frame]) {
      window.document.dispatchEvent(new window.CustomEvent('__sq_req__', { detail: 'call' }));
    }

    assert.deepEqual(page.sent.map((message) => JSON.parse(message)), [{ invokeKey: 'key', data: 'call' }]);
    assert.equal(typeof page.window.qt.webChannelTransport.send, 'function');
    assert.deepEqual(frame.sent, []);
    assert.equal(typeof frame.window.qt, 'undefined');
  });

  it('a download is left to the WebView', () => {
    const { page, frame } = openPageWithFrame('inline_download_interceptor.js');
    const taken = ({ window }) => {
      const link = window.document.createElement('a');
      link.download = 'note.txt';
      link.href = 'data:text/plain,hi';
      window.document.body.append(link);
      return !link.dispatchEvent(new window.Event('click', { bubbles: true, cancelable: true }));
    };

    assert.equal(taken(page), true);
    assert.equal(taken(frame), false);
  });

  it('media is reported, by each document for itself', () => {
    const { page, frame } = openPageWithFrame('media_playback_watcher.js');
    for (const { window } of [page, frame]) {
      const audio = window.document.createElement('audio');
      Object.defineProperty(audio, 'paused', { value: false });
      window.document.body.append(audio);
      audio.dispatchEvent(new window.Event('playing'));
    }

    assert.match(page.sent.join(), /^mwvMedia:1:[a-z0-9]+$/);
    assert.match(frame.sent.join(), /^mwvMedia:1:[a-z0-9]+$/);
    assert.notEqual(page.sent[0], frame.sent[0]);
  });
});
