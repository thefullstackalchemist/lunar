// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// chrome://notes-panel: the notes tree in the side panel. Picking a note
// shows it in the middle of the window (chrome://notes).

import {api, badName, baseName, dirName, join, openNote, sendWithPromise,
        title} from './api.js';

const $ = id => document.getElementById(id);
const REFRESH_MS = 5000;

const state = {
  entries: [],  // {path, dir, modified}
  target: localStorage.getItem('target') || '',
  selected: '',
  expanded: new Set(JSON.parse(localStorage.getItem('expanded') || '["Pages"]')),
  signature: '',
};

function status(text) {
  $('status').textContent = text;
  if (text) setTimeout(() => $('status').textContent === text &&
                             ($('status').textContent = ''), 4000);
}
const fail = error => {
  console.error(error);
  status(error.message || String(error));
};

async function loadTree() {
  const {root, entries} = await api('list');
  $('folder-path').textContent = root;
  $('folder-path').title = root;
  // Skips re-rendering (and losing hover) when nothing changed.
  const signature = root + JSON.stringify(entries);
  if (signature === state.signature) return;
  state.signature = signature;
  state.entries = entries;
  if (state.target && !entries.some(e => e.dir && e.path === state.target)) {
    setTarget('');
  }
  renderTree();
}

function setTarget(path) {
  state.target = path;
  localStorage.setItem('target', path);
}

function renderTree() {
  const top = {folders: new Map(), notes: []};
  const folderFor = path => {
    let node = top;
    for (const part of path ? path.split('/') : []) {
      if (!node.folders.has(part)) {
        node.folders.set(part, {folders: new Map(), notes: []});
      }
      node = node.folders.get(part);
    }
    return node;
  };
  for (const entry of state.entries) {
    if (entry.dir) {
      folderFor(entry.path);
    } else {
      folderFor(dirName(entry.path)).notes.push(entry);
    }
  }
  $('tree').replaceChildren(...rows(top, ''));
  $('target').textContent = 'New notes go in: ' + (state.target || 'top level');
}

function rows(node, prefix) {
  const out = [];
  const names = [...node.folders.keys()].sort((a, b) => {
    // Pages (from highlights) first.
    if (!prefix && (a === 'Pages') !== (b === 'Pages')) {
      return a === 'Pages' ? -1 : 1;
    }
    return a.localeCompare(b);
  });
  for (const name of names) {
    const path = join(prefix, name);
    const open = state.expanded.has(path);
    const row = makeRow(open ? '▾' : '▸', name, path, true);
    row.classList.toggle('target', state.target === path);
    row.addEventListener('click', () => {
      open ? state.expanded.delete(path) : state.expanded.add(path);
      localStorage.setItem('expanded', JSON.stringify([...state.expanded]));
      setTarget(path);
      renderTree();
    });
    out.push(row);
    if (open) {
      const children = document.createElement('div');
      children.className = 'children';
      children.append(...rows(node.folders.get(name), path));
      out.push(children);
    }
  }
  for (const note of node.notes.sort((a, b) =>
           title(a.path).localeCompare(title(b.path)))) {
    const row = makeRow('·', title(note.path), note.path, false);
    row.classList.toggle('active', state.selected === note.path);
    row.addEventListener('click', () => {
      state.selected = note.path;
      renderTree();
      openNote(note.path);
    });
    out.push(row);
  }
  return out;
}

function makeRow(icon, label, path, isFolder) {
  const row = document.createElement('div');
  row.className = 'row';
  row.setAttribute('role', 'treeitem');
  row.title = path;
  const iconSpan = document.createElement('span');
  iconSpan.className = 'icon';
  iconSpan.textContent = icon;
  const labelSpan = document.createElement('span');
  labelSpan.className = 'label';
  labelSpan.textContent = label;
  row.append(iconSpan, labelSpan,
             action('✎', 'Rename', () => renameEntry(path, isFolder)),
             action('✕', 'Delete', () => deleteEntry(path, isFolder)));

  // Drag notes and folders into folders (or onto empty space: top level).
  row.draggable = true;
  row.addEventListener('dragstart', e => {
    e.dataTransfer.setData('text/x-lunar-note', path);
  });
  if (isFolder) {
    row.addEventListener('dragover', e => {
      if (e.dataTransfer.types.includes('text/x-lunar-note')) {
        e.preventDefault();
        row.classList.add('drop');
      }
    });
    row.addEventListener('dragleave', () => row.classList.remove('drop'));
    row.addEventListener('drop', e => {
      e.preventDefault();
      e.stopPropagation();
      row.classList.remove('drop');
      const from = e.dataTransfer.getData('text/x-lunar-note');
      if (from && path !== from && !path.startsWith(from + '/')) {
        moveTo(from, join(path, baseName(from))).catch(fail);
      }
    });
  }
  return row;
}

function action(text, label, run) {
  const button = document.createElement('button');
  button.className = 'act';
  button.textContent = text;
  button.title = label;
  button.addEventListener('click', e => {
    e.stopPropagation();
    run();
  });
  return button;
}

async function moveTo(from, to) {
  if (from === to) return;
  const {path} = await api('move', from, to);
  if (state.selected === from) {
    state.selected = path;
    openNote(path);
  }
  await loadTree();
}

async function renameEntry(path, isFolder) {
  const old = isFolder ? baseName(path) : title(path);
  const name = prompt('New name', old)?.trim();
  if (!name || name === old) return;
  if (badName(name)) {
    status('Names can’t contain / or start with a dot.');
    return;
  }
  await moveTo(path, join(dirName(path), isFolder ? name : name + '.md'))
      .catch(fail);
}

async function deleteEntry(path, isFolder) {
  const what = isFolder ? `the folder “${baseName(path)}” and its notes` :
                          `“${title(path)}”`;
  if (!confirm(`Delete ${what}? It goes to the .trash folder inside your ` +
               'notes folder.')) {
    return;
  }
  try {
    await api('trash', path);
    await loadTree();
  } catch (error) {
    fail(error);
  }
}

$('new-note').addEventListener('click', async () => {
  const name = prompt('Note name')?.trim();
  if (!name) return;
  try {
    const {path} = await api('create', state.target, name);
    if (state.target) state.expanded.add(state.target);
    state.selected = path;
    await loadTree();
    openNote(path);
  } catch (error) {
    fail(error);
  }
});

$('new-folder').addEventListener('click', async () => {
  const name = prompt('Folder name')?.trim();
  if (!name) return;
  if (badName(name)) {
    status('Names can’t contain / or start with a dot.');
    return;
  }
  try {
    const {path} = await api('createFolder', join(state.target, name));
    state.expanded.add(path);
    setTarget(path);
    await loadTree();
  } catch (error) {
    fail(error);
  }
});

$('close-panel').addEventListener('click', () => chrome.send('closePanel'));

// Dropping on empty space moves to the top level; clicking it targets it.
$('tree').addEventListener('dragover', e => {
  if (e.dataTransfer.types.includes('text/x-lunar-note')) e.preventDefault();
});
$('tree').addEventListener('drop', e => {
  e.preventDefault();
  const from = e.dataTransfer.getData('text/x-lunar-note');
  if (from && dirName(from)) moveTo(from, baseName(from)).catch(fail);
});
$('tree').addEventListener('click', e => {
  if (e.target === $('tree')) {
    setTarget('');
    renderTree();
  }
});

let searchTimer = 0;
$('search').addEventListener('input', () => {
  clearTimeout(searchTimer);
  searchTimer = setTimeout(search, 250);
});

async function search() {
  const query = $('search').value.trim();
  $('results').hidden = !query;
  $('tree').hidden = !!query;
  $('target').hidden = !!query;
  if (!query) return;
  const results = await api('search', query).catch(error => {
    fail(error);
    return [];
  });
  $('results').replaceChildren(...(results.length ? results.map(result => {
    const node = document.createElement('div');
    node.className = 'result';
    const path = document.createElement('div');
    path.className = 'path';
    path.textContent = result.path.replace(/\.md$/i, '');
    const text = document.createElement('div');
    text.className = 'text';
    text.textContent = result.line ? result.text : '(name)';
    node.append(path, text);
    node.addEventListener('click', () => openNote(result.path, result.line));
    return node;
  }) : [Object.assign(document.createElement('div'),
                      {className: 'result', textContent: 'Nothing found'})]));
}

async function changeFolder(message) {
  const result = await sendWithPromise(message);
  if (!result) return;
  setTarget('');
  state.selected = '';
  state.signature = '';
  await loadTree();
}

$('folder').addEventListener('click', () => changeFolder('chooseFolder').catch(fail));
$('reset-folder').addEventListener('click',
                                   () => changeFolder('resetFolder').catch(fail));

// New page notes (from highlights) and outside edits show up on their own.
setInterval(() => {
  if (document.visibilityState === 'visible' && !$('search').value) {
    loadTree().catch(() => {});
  }
}, REFRESH_MS);
document.addEventListener('visibilitychange', () => {
  if (document.visibilityState === 'visible') loadTree().catch(fail);
});

// Errors loading the list stay on screen.
loadTree().catch(error => {
  console.error(error);
  $('status').textContent = 'Couldn’t load notes: ' + (error.message || error);
});
