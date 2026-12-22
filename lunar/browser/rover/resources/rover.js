// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Rover's panel (chrome://rover). Rover runs in the browser; the page asks it
// over chrome.send. Text is always set with textContent, never as HTML.

import './strings.m.js';
import {sendWithPromise} from '//resources/js/cr.js';
import {loadTimeData} from '//resources/js/load_time_data.js';

const $ = (id) => document.getElementById(id);
const messages = $('messages');
const input = $('input');

async function api(method, arg) {
  try {
    return await sendWithPromise('rover', method, arg);
  } catch (err) {
    throw new Error(typeof err === 'string' ? err : 'Rover ran into a problem.');
  }
}

function add(kind, text, tools = []) {
  messages.querySelector('.welcome')?.remove();
  const el = document.createElement('div');
  el.className = `msg ${kind}`;
  if (tools.length) {
    const t = document.createElement('span');
    t.className = 'tools';
    t.textContent =
        `Used ${[...new Set(tools)].join(', ').replaceAll('_', ' ')}`;
    el.append(t);
  }
  el.append(document.createTextNode(text));
  messages.append(el);
  messages.scrollTop = messages.scrollHeight;
  return el;
}

function welcome() {
  const el = document.createElement('p');
  el.className = 'welcome';
  el.textContent =
      'Ask about your tabs, folders or bookmarks, or ask Rover to tidy them.';
  messages.append(el);
}

// Rover wants to change tabs: nothing happens until the user approves.
function confirmCard(pending) {
  const card = document.createElement('div');
  card.className = 'confirm';
  const p = document.createElement('p');
  p.textContent = pending.summary;
  const list = document.createElement('ul');
  for (const item of pending.items) {
    const li = document.createElement('li');
    li.textContent = item;
    list.append(li);
  }
  const buttons = document.createElement('div');
  buttons.className = 'buttons';
  const cancel = document.createElement('button');
  cancel.type = 'button';
  cancel.textContent = 'Cancel';
  const approve = document.createElement('button');
  approve.type = 'button';
  approve.className = 'approve';
  approve.textContent = pending.verb;
  buttons.append(cancel, approve);
  card.append(p, list, buttons);
  messages.append(card);
  messages.scrollTop = messages.scrollHeight;

  const decide = async (ok) => {
    cancel.disabled = approve.disabled = true;
    card.classList.add('done');
    buttons.replaceChildren(ok ? 'Approved' : 'Cancelled');
    await answer(api('confirm', ok));
  };
  cancel.onclick = () => decide(false);
  approve.onclick = () => decide(true);
  approve.focus();
}

async function answer(request) {
  const thinking = add('rover thinking', 'Thinking…');
  try {
    const result = await request;
    thinking.remove();
    if (result.pending) {
      confirmCard(result.pending);
    } else {
      add('rover', result.reply, result.tools);
      // Memory updates in the background; pick them up shortly after.
      setTimeout(refresh, 4000);
    }
  } catch (err) {
    thinking.remove();
    add('rover error', err.message);
  }
}

function render(state) {
  $('status').textContent =
      `${state.model}${state.browser ? '' : ' · can\'t see tabs yet'}`;
  $('cloud-hint').textContent = !state.cloudAvailable
      ? 'No cloud model is set up, so Rover stays local either way.'
      : $('allow-cloud').checked
      ? 'Rover may use the cloud model: tab titles and addresses it looks ' +
          'at are sent to it.'
      : 'Rover uses only the local model. Nothing from this profile leaves ' +
          'your Mac.';
  $('tidy').hidden = !state.stale || Boolean(state.pending);
  $('tidy-text').textContent =
      `${state.stale} tab${state.stale === 1 ? '' : 's'} unused for a week`;
  const list = $('facts');
  list.replaceChildren();
  if (!state.facts.length) {
    const li = document.createElement('li');
    li.className = 'empty';
    li.textContent = 'Nothing yet. Rover learns as you chat.';
    list.append(li);
  }
  for (const fact of state.facts) {
    const li = document.createElement('li');
    const kind = document.createElement('span');
    kind.className = 'kind';
    kind.textContent = fact.kind;
    const text = document.createElement('span');
    text.className = 'text';
    text.textContent = fact.text;
    const remove = document.createElement('button');
    remove.type = 'button';
    remove.textContent = '×';
    remove.setAttribute('aria-label', `Forget: ${fact.text}`);
    remove.onclick = async () =>
        render(await api('forget', fact.id));
    li.append(kind, text, remove);
    list.append(li);
  }
}

async function refresh() {
  try {
    render(await api('state'));
  } catch {
    // Shown when the user next sends a message.
  }
}

$('composer').onsubmit = (e) => {
  e.preventDefault();
  const text = input.value.trim();
  if (!text) {
    return;
  }
  input.value = '';
  input.style.height = '';
  add('user', text);
  answer(api('chat', text));
};

input.onkeydown = (e) => {
  if (e.key === 'Enter' && !e.shiftKey && !e.isComposing) {
    e.preventDefault();
    $('composer').requestSubmit();
  }
};
input.oninput = () => {
  input.style.height = '';
  input.style.height = `${input.scrollHeight}px`;
};

$('memory-toggle').onclick = async () => {
  const panel = $('memory');
  panel.hidden = !panel.hidden;
  $('memory-toggle').setAttribute('aria-expanded', String(!panel.hidden));
  if (!panel.hidden) {
    await refresh();
  }
};

// Like cls: empties the screen and the remembered exchanges (facts stay).
async function clear() {
  messages.replaceChildren();
  welcome();
  input.focus();
  await api('new').then(render).catch(() => {});
}
$('clear').onclick = clear;
document.addEventListener('keydown', (e) => {
  if (e.ctrlKey && e.key.toLowerCase() === 'l') {
    e.preventDefault();
    clear();
  }
});

// Data rules live in the browser: the page sets them there, Rover only reads
// them.
const allowCloud = $('allow-cloud');
allowCloud.checked = loadTimeData.getBoolean('allowCloudAI');
allowCloud.onchange = () => {
  chrome.send('setAllowCloudAI', [allowCloud.checked]);
  setTimeout(refresh, 300);
};
$('blocked').value = loadTimeData.getString('blockedSites');
$('save-blocked').onclick = () => {
  const sites = $('blocked').value.split('\n').map((s) => s.trim())
      .filter(Boolean);
  chrome.send('setBlockedSites', [sites]);
  $('save-blocked').textContent = 'Saved';
  setTimeout(() => $('save-blocked').textContent = 'Save sites', 2000);
};

// Models: the local one, and a cloud one used only where allowed.
$('ollama-model').value = loadTimeData.getString('ollamaModel');
$('openrouter-model').value = loadTimeData.getString('openRouterModel');
const keyHint = (set) => $('openrouter-key').placeholder =
    set ? 'Key saved (type - to remove)' : 'OpenRouter key (optional)';
keyHint(loadTimeData.getBoolean('openRouterKeySet'));
$('save-models').onclick = () => {
  const key = $('openrouter-key').value.trim();
  chrome.send('setRoverModels', [{
    ollamaModel: $('ollama-model').value,
    openRouterModel: $('openrouter-model').value,
    openRouterKey: key,
  }]);
  if (key) {
    keyHint(key !== '-');
  }
  $('openrouter-key').value = '';
  $('save-models').textContent = 'Saved';
  setTimeout(() => $('save-models').textContent = 'Save models', 2000);
  setTimeout(refresh, 300);
};

$('tidy-go').onclick = () => {
  $('tidy').hidden = true;
  answer(api('tidy'));
};

$('learn').onclick = async (e) => {
  const button = e.currentTarget;
  button.disabled = true;
  button.textContent = 'Learning…';
  try {
    const state = await api('learn');
    render(state);
    button.textContent = `Learned ${state.added} new things`;
  } catch (err) {
    button.textContent = err.message;
  }
  setTimeout(() => {
    button.disabled = false;
    button.textContent = 'Learn from my bookmarks and tabs';
  }, 3000);
};

// Show the recent conversation Rover still remembers.
try {
  const state = await api('state');
  render(state);
  if (!state.history.length) {
    welcome();
  }
  for (const turn of state.history) {
    add('user', turn.user);
    add('rover', turn.rover);
  }
  if (state.pending) {
    confirmCard(state.pending);
  }
} catch (err) {
  $('status').textContent = '';
  add('rover error', err.message);
}

$('close-panel').addEventListener('click', () => chrome.send('closePanel'));
