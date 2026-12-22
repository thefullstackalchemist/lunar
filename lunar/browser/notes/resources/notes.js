// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// chrome://notes: one note in the middle of the window, picked in the Notes
// side panel. ?open=<path>[&line=n] or ?page=<address> (the tab graph).

import * as CM from './codemirror.next.js';
import {api, dirName, title} from './api.js';
import {livePreview} from './live.js';
import {render} from './markdown.js';

const $ = id => document.getElementById(id);
const SAVE_DELAY_MS = 700;
const params = new URLSearchParams(location.search);

const note = {path: '', modified: 0, dirty: false};
let view = null;
let mode = localStorage.getItem('mode') || 'live';
if (!['live', 'source', 'reading'].includes(mode)) mode = 'live';
const preview = new CM.Compartment();

function status(text) {
  $('status').textContent = text;
}
const fail = error => {
  console.error(error);
  status(error.message || String(error));
};

// ---------------------------------------------------------------- Saving

let saveTimer = 0;

function onEdit() {
  note.dirty = true;
  status('');
  clearTimeout(saveTimer);
  saveTimer = setTimeout(save, SAVE_DELAY_MS);
}

async function save() {
  clearTimeout(saveTimer);
  if (!note.dirty || !view) return;
  const text = view.state.doc.toString();
  try {
    const {modified} = await api('write', note.path, text);
    note.modified = modified;
    if (view.state.doc.toString() === text) note.dirty = false;
    status('Saved');
  } catch (error) {
    fail(error);
  }
}

// ---------------------------------------------------------------- Links

function onLink(href) {
  if (/^https?:|^mailto:/i.test(href)) {
    window.open(href, '_blank', 'noopener');
  } else if (href.startsWith('chrome://notes')) {
    location.href = href;
  }
}

async function onWiki(name) {
  await save();
  const {entries} = await api('list');
  const wanted = name.toLowerCase();
  const found = entries.find(e => !e.dir && title(e.path).toLowerCase() === wanted);
  if (found) {
    location.search = '?open=' + encodeURIComponent(found.path);
    return;
  }
  if (!confirm(`There's no note called “${name}”. Make it?`)) return;
  const {path} = await api('create', dirName(note.path), name);
  location.search = '?open=' + encodeURIComponent(path);
}

// ---------------------------------------------------------------- Modes

function setMode(next) {
  mode = next;
  localStorage.setItem('mode', mode);
  document.body.dataset.mode = mode;
  for (const button of document.querySelectorAll('.modes button')) {
    button.classList.toggle('on', button.dataset.mode === mode);
  }
  if (!view) return;
  view.dispatch({
    effects: preview.reconfigure(
        mode === 'live' ? livePreview({onLink, onWiki: n => onWiki(n).catch(fail)})
                        : []),
  });
  const reading = mode === 'reading';
  $('editor').hidden = reading;
  $('preview').hidden = !reading;
  if (reading) {
    renderReading();
  } else {
    view.focus();
  }
}

function renderReading() {
  render(view.state.doc.toString(), $('preview'), {
    onWiki: name => onWiki(name).catch(fail),
    onToggle: (line, checked) => {
      const target = view.state.doc.line(line + 1);
      const at = target.text.search(/\[[ xX]\]/);
      if (at < 0) return;
      view.dispatch({
        changes: {from: target.from + at, to: target.from + at + 3,
                  insert: checked ? '[x]' : '[ ]'},
      });
    },
  });
}

for (const button of document.querySelectorAll('.modes button')) {
  button.addEventListener('click', () => setMode(button.dataset.mode));
}

document.addEventListener('keydown', e => {
  if (!(e.metaKey || e.ctrlKey)) return;
  if (e.key === 's') {
    e.preventDefault();
    note.dirty = true;
    save();
  } else if (e.key === 'e') {
    e.preventDefault();
    setMode(mode === 'reading' ? 'live' : 'reading');
  }
});

// ---------------------------------------------------------------- Opening

function goToLine(number) {
  const line = view.state.doc.line(
      Math.min(Math.max(1, number), view.state.doc.lines));
  view.dispatch({
    selection: {anchor: line.from, head: line.to},
    effects: CM.EditorView.scrollIntoView(line.from, {y: 'center'}),
  });
  view.focus();
}

async function start() {
  setMode(mode);
  let path = params.get('open') || '';
  const page = params.get('page');
  if (page) {
    path = (await api('pageNote', page)).path;
    if (!path) {
      status('This page has no note yet. Highlight something on it to start one.');
      return;
    }
    history.replaceState(null, '', '?open=' + encodeURIComponent(path));
  }
  if (!path) return;

  const {text, modified} = await api('read', path);
  note.path = path;
  note.modified = modified;
  document.title = title(path);
  $('crumb').textContent = path.replace(/\.md$/i, '');
  document.body.classList.add('has-note');

  const md = await CM.markdown();
  view = new CM.EditorView({
    parent: $('editor'),
    state: CM.EditorState.create({
      doc: text,
      extensions: [
        CM.history(),
        CM.drawSelection(),
        CM.EditorView.lineWrapping,
        // Enter continues lists and quotes.
        md.markdown({base: md.markdownLanguage}),
        CM.keymap.of([
          {key: 'Tab', run: CM.indentMore, shift: CM.indentLess},
          ...CM.historyKeymap,
          ...CM.standardKeymap,
        ]),
        preview.of([]),
        CM.EditorView.updateListener.of(update => {
          if (update.docChanged) {
            onEdit();
            if (mode === 'reading') renderReading();
          }
        }),
      ],
    }),
  });
  setMode(mode);
  const line = Number(params.get('line'));
  if (line > 0) goToLine(line);
}

// Notes changed elsewhere (Obsidian, a new highlight) reload on return,
// unless there are unsaved edits here.
window.addEventListener('focus', async () => {
  if (!view || note.dirty) return;
  const {entries} = await api('list').catch(() => ({entries: []}));
  const entry = entries.find(e => e.path === note.path);
  if (!entry || entry.modified <= note.modified) return;
  const {text, modified} = await api('read', note.path).catch(() => ({}));
  if (text === undefined || note.dirty) return;
  note.modified = modified;
  const head = Math.min(view.state.selection.main.head, text.length);
  view.dispatch({
    changes: {from: 0, to: view.state.doc.length, insert: text},
    selection: {anchor: head},
  });
  note.dirty = false;
  status('Updated from disk');
});

window.addEventListener('beforeunload', () => {
  if (note.dirty) save();
});

start().catch(fail);
