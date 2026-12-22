// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// A small Markdown renderer for chrome://notes. It builds DOM nodes, never
// HTML strings, so a note can't inject markup or script. Covers what notes
// use: headings, quotes, lists and tasks, code, tables, rules, links,
// [[wiki links]], ==highlights==, **bold**, *italic*, ~~strike~~.

const SAFE_URL = /^(https?:|mailto:|chrome:\/\/notes)/i;

function el(tag, attrs = {}, ...children) {
  const node = document.createElement(tag);
  for (const [key, value] of Object.entries(attrs)) {
    if (key === 'class') {
      node.className = value;
    } else {
      node.setAttribute(key, value);
    }
  }
  for (const child of children) {
    node.append(child);
  }
  return node;
}

// Inline spans, first match wins at each position.
const INLINE = new RegExp([
  '`([^`]+)`',                                    // 1 code
  '\\[\\[([^\\]|]+)(?:\\|([^\\]]+))?\\]\\]',      // 2,3 wiki link
  '!\\[([^\\]]*)\\]\\(([^)\\s]+)\\)',             // 4,5 image
  '\\[([^\\]]+)\\]\\(([^)\\s]+)\\)',              // 6,7 link
  '<(https?:\\/\\/[^>\\s]+)>',                    // 8 autolink
  '(https?:\\/\\/[^\\s<)]+[^\\s<).,;:!?\'"])',    // 9 bare URL
  '\\*\\*(.+?)\\*\\*',                            // 10 bold
  '__(.+?)__',                                    // 11 bold
  '\\*([^*\\s](?:.*?[^*\\s])?)\\*',               // 12 italic
  '(?<![\\w])_([^_\\s](?:.*?[^_\\s])?)_(?![\\w])',// 13 italic
  '~~(.+?)~~',                                    // 14 strike
  '==(.+?)==',                                    // 15 highlight
].join('|'));

function link(href, children, ctx) {
  if (!SAFE_URL.test(href)) {
    return document.createTextNode(children.map(
        c => typeof c === 'string' ? c : c.textContent).join(''));
  }
  const a = el('a', {href, title: href});
  if (!href.startsWith('chrome://notes')) {
    a.target = '_blank';
    a.rel = 'noopener noreferrer';
  }
  a.append(...children);
  return a;
}

function inline(text, ctx) {
  const out = [];
  let last = 0;
  // A regex of its own: spans nest, so this runs recursively.
  const spans = new RegExp(INLINE.source, 'g');
  for (let m; (m = spans.exec(text));) {
    if (m.index > last) out.push(text.slice(last, m.index));
    last = spans.lastIndex;
    if (m[1] !== undefined) {
      out.push(el('code', {}, m[1]));
    } else if (m[2] !== undefined) {
      const name = m[2].trim();
      const a = el('a', {href: '#', class: 'wiki', title: name}, m[3] || name);
      if (ctx.hasNote && !ctx.hasNote(name)) a.classList.add('missing');
      a.addEventListener('click', e => {
        e.preventDefault();
        ctx.onWiki?.(name);
      });
      out.push(a);
    } else if (m[5] !== undefined) {
      out.push(/^https:/i.test(m[5]) ?
          el('img', {src: m[5], alt: m[4], loading: 'lazy'}) : m[4]);
    } else if (m[7] !== undefined) {
      out.push(link(m[7], inline(m[6], ctx), ctx));
    } else if (m[8] !== undefined || m[9] !== undefined) {
      const url = m[8] ?? m[9];
      out.push(link(url, [url], ctx));
    } else if (m[10] !== undefined || m[11] !== undefined) {
      out.push(el('strong', {}, ...inline(m[10] ?? m[11], ctx)));
    } else if (m[12] !== undefined || m[13] !== undefined) {
      out.push(el('em', {}, ...inline(m[12] ?? m[13], ctx)));
    } else if (m[14] !== undefined) {
      out.push(el('del', {}, ...inline(m[14], ctx)));
    } else if (m[15] !== undefined) {
      out.push(el('mark', {}, ...inline(m[15], ctx)));
    }
  }
  if (last < text.length) out.push(text.slice(last));
  return out;
}

const LIST_ITEM = /^(\s*)([-*+]|\d+[.)])\s+(.*)$/;
const TABLE_RULE = /^\s*\|?\s*:?-{2,}:?\s*(\|\s*:?-{2,}:?\s*)*\|?\s*$/;

function cells(line) {
  return line.trim().replace(/^\|/, '').replace(/\|$/, '').split('|')
      .map(c => c.trim());
}

// Renders `lines` (with their 0-based source line numbers from `first`).
function blocks(lines, first, ctx) {
  const out = [];
  let i = 0;
  const isBlank = s => !s.trim();
  while (i < lines.length) {
    const line = lines[i];
    let m;
    if (isBlank(line)) {
      i++;
    } else if ((m = line.match(/^\s*(```|~~~)\s*(\S*)/))) {
      const fence = m[1];
      const body = [];
      for (i++; i < lines.length && !lines[i].trim().startsWith(fence); i++) {
        body.push(lines[i]);
      }
      i++;
      out.push(el('pre', {}, el('code', {}, body.join('\n'))));
    } else if ((m = line.match(/^(#{1,6})\s+(.*?)\s*#*\s*$/))) {
      out.push(el('h' + m[1].length, {}, ...inline(m[2], ctx)));
      i++;
    } else if (/^\s*([-*_])(\s*\1){2,}\s*$/.test(line)) {
      out.push(el('hr'));
      i++;
    } else if (/^\s*>/.test(line)) {
      const start = i;
      const inner = [];
      for (; i < lines.length && /^\s*>/.test(lines[i]); i++) {
        inner.push(lines[i].replace(/^\s*> ?/, ''));
      }
      out.push(el('blockquote', {}, ...blocks(inner, first + start, ctx)));
    } else if (LIST_ITEM.test(line)) {
      out.push(list(lines, first, i, ctx, n => (i = n)));
    } else if (line.includes('|') && i + 1 < lines.length &&
               TABLE_RULE.test(lines[i + 1])) {
      const table = el('table');
      table.append(el('thead', {}, el('tr', {},
          ...cells(line).map(c => el('th', {}, ...inline(c, ctx))))));
      const body = el('tbody');
      for (i += 2; i < lines.length && lines[i].includes('|') &&
           !isBlank(lines[i]); i++) {
        body.append(el('tr', {},
            ...cells(lines[i]).map(c => el('td', {}, ...inline(c, ctx)))));
      }
      table.append(body);
      out.push(table);
    } else {
      const p = el('p');
      for (let first_line = true; i < lines.length && !isBlank(lines[i]) &&
           !/^(#{1,6}\s|\s*>|\s*(```|~~~))/.test(lines[i]) &&
           !LIST_ITEM.test(lines[i]); i++) {
        if (!first_line) p.append(el('br'));
        p.append(...inline(lines[i].trim(), ctx));
        first_line = false;
      }
      out.push(p);
    }
  }
  return out;
}

// A list starting at `start`; deeper-indented items nest. Reports where it
// stopped through `done`.
function list(lines, first, start, ctx, done) {
  const indent = lines[start].match(LIST_ITEM)[1].length;
  const ordered = /\d/.test(lines[start].match(LIST_ITEM)[2]);
  const node = el(ordered ? 'ol' : 'ul');
  let i = start;
  let item = null;
  while (i < lines.length) {
    const m = lines[i].match(LIST_ITEM);
    if (!m) {
      // Continuation lines of an item.
      if (item && lines[i].trim() && /^\s+/.test(lines[i])) {
        item.append(' ', ...inline(lines[i].trim(), ctx));
        i++;
        continue;
      }
      break;
    }
    if (m[1].length > indent && item) {
      item.append(list(lines, first, i, ctx, n => (i = n)));
      continue;
    }
    if (m[1].length < indent ||
        /\d/.test(m[2]) !== ordered) {
      break;
    }
    const task = m[3].match(/^\[([ xX])\]\s+(.*)$/);
    if (task) {
      const box = el('input', {type: 'checkbox'});
      box.checked = task[1] !== ' ';
      const line = first + i;
      box.addEventListener('change', () => ctx.onToggle?.(line, box.checked));
      item = el('li', {class: 'task'}, box, ...inline(task[2], ctx));
    } else {
      item = el('li', {}, ...inline(m[3], ctx));
    }
    node.append(item);
    i++;
  }
  done(i);
  return node;
}

// Splits off YAML front matter: {meta, body, offset}.
export function frontMatter(text) {
  const meta = {};
  if (!text.startsWith('---\n')) return {meta, body: text, offset: 0};
  const end = text.indexOf('\n---', 3);
  if (end < 0) return {meta, body: text, offset: 0};
  for (const line of text.slice(4, end).split('\n')) {
    const m = line.match(/^(\w+):\s*(.*)$/);
    if (m) {
      let value = m[2].trim();
      if (value.startsWith('"')) {
        try { value = JSON.parse(value); } catch {}
      }
      meta[m[1]] = value;
    }
  }
  const after = text.indexOf('\n', end + 4);
  const body = after < 0 ? '' : text.slice(after + 1);
  const offset = text.slice(0, text.length - body.length).split('\n').length - 1;
  return {meta, body, offset};
}

// Renders `text` into `container`. `ctx` may have onWiki(name),
// hasNote(name) and onToggle(line, checked) for task boxes.
export function render(text, container, ctx = {}) {
  const {meta, body, offset} = frontMatter(text);
  container.replaceChildren();
  if (meta.url && SAFE_URL.test(meta.url)) {
    container.append(el('div', {class: 'source'}, '↗ ',
        link(meta.url, [meta.url], ctx)));
  }
  container.append(...blocks(body.split('\n'), offset, ctx));
}
