// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Shared by chrome://notes and chrome://notes-panel.

import {sendWithPromise} from '//resources/js/cr.js';

export {sendWithPromise};

// A notes request (see NotesStore::Call); rejects with the store's error.
export async function api(method, ...args) {
  const result = await sendWithPromise('notes', method, ...args);
  if (result && result.error) throw new Error(result.error);
  return result;
}

export const baseName = path => path.split('/').pop();
export const dirName = path =>
    path.includes('/') ? path.slice(0, path.lastIndexOf('/')) : '';
export const title = path => baseName(path).replace(/\.md$/i, '');
export const join = (dir, name) => dir ? dir + '/' + name : name;

// Shows a note in the middle of the window (from the side panel).
export function openNote(path, line = 0) {
  chrome.send('openNote', line ? [path, line] : [path]);
}

// Note names: no slashes, no leading dot (hidden).
export function badName(name) {
  return /[\/\\]/.test(name) || name.startsWith('.');
}
