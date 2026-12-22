// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Live Preview for CodeMirror 6, as in Obsidian: Markdown is shown formatted,
// and its marks (#, **, [](), >, -) appear only on lines being edited. Only
// decorations: the text in the file is never changed by showing it.

import {Decoration, EditorView, ViewPlugin, WidgetType, syntaxTree} from
    './codemirror.next.js';

const HEADINGS = {
  ATXHeading1: 1, ATXHeading2: 2, ATXHeading3: 3,
  ATXHeading4: 4, ATXHeading5: 5, ATXHeading6: 6,
};
// Inline marks hidden away from the cursor.
const INLINE_MARKS = new Set(['EmphasisMark', 'StrikethroughMark']);
const INLINE_STYLE = {
  Emphasis: 'cm-lp-em',
  StrongEmphasis: 'cm-lp-strong',
  Strikethrough: 'cm-lp-strike',
  InlineCode: 'cm-lp-code',
};

class BulletWidget extends WidgetType {
  eq() {
    return true;
  }
  toDOM() {
    const span = document.createElement('span');
    span.className = 'cm-lp-bullet';
    span.textContent = '•';
    return span;
  }
}

class CheckboxWidget extends WidgetType {
  constructor(checked, pos) {
    super();
    this.checked = checked;
    this.pos = pos;
  }
  eq(other) {
    return other.checked === this.checked && other.pos === this.pos;
  }
  toDOM(view) {
    const box = document.createElement('input');
    box.type = 'checkbox';
    box.className = 'cm-lp-task';
    box.checked = this.checked;
    box.addEventListener('mousedown', e => e.preventDefault());
    box.addEventListener('click', e => {
      e.preventDefault();
      view.dispatch({
        changes: {from: this.pos, to: this.pos + 3,
                  insert: this.checked ? '[ ]' : '[x]'},
      });
    });
    return box;
  }
  ignoreEvent() {
    return false;
  }
}

const hidden = Decoration.replace({});
const bullet = Decoration.replace({widget: new BulletWidget()});

// Lines touched by the selection: they show their Markdown as typed.
function activeLines(state) {
  const lines = new Set();
  for (const range of state.selection.ranges) {
    const first = state.doc.lineAt(range.from).number;
    const last = state.doc.lineAt(range.to).number;
    for (let n = first; n <= last; n++) lines.add(n);
  }
  return lines;
}

function build(view) {
  const {state} = view;
  const {doc} = state;
  const active = activeLines(state);
  const isActive = (from, to = from) => {
    const first = doc.lineAt(from).number;
    const last = doc.lineAt(to).number;
    for (let n = first; n <= last; n++) {
      if (active.has(n)) return true;
    }
    return false;
  };
  const out = [];
  const lineClass = (pos, cls) =>
      out.push(Decoration.line({class: cls}).range(doc.lineAt(pos).from));
  const linesClass = (from, to, cls) => {
    for (let n = doc.lineAt(from).number; n <= doc.lineAt(to).number; n++) {
      out.push(Decoration.line({class: cls}).range(doc.line(n).from));
    }
  };
  // Hides [from, to) plus one following space, within a line.
  const hide = (from, to, withSpace = false) => {
    const end = withSpace && doc.sliceString(to, to + 1) === ' ' ? to + 1 : to;
    if (end > from) out.push(hidden.range(from, end));
  };
  const code = []; // [from, to) of code, where ==x== and [[x]] don't apply

  // Front matter: dimmed, like Obsidian's properties.
  let bodyFrom = 0;
  if (doc.sliceString(0, 4) === '---\n') {
    const text = doc.toString();
    const end = text.indexOf('\n---', 3);
    if (end > 0) {
      bodyFrom = doc.lineAt(end + 1).to;
      linesClass(0, bodyFrom, 'cm-lp-meta');
      code.push([0, bodyFrom]);
    }
  }

  for (const {from, to} of view.visibleRanges) {
    syntaxTree(state).iterate({
      from, to,
      enter: node => {
        if (node.to <= bodyFrom) return false;
        const name = node.name;
        if (HEADINGS[name]) {
          lineClass(node.from, 'cm-lp-h cm-lp-h' + HEADINGS[name]);
          return;
        }
        if (name === 'HeaderMark') {
          if (!isActive(node.from)) hide(node.from, node.to, true);
          return;
        }
        if (INLINE_STYLE[name]) {
          if (node.to > node.from) {
            out.push(Decoration.mark({class: INLINE_STYLE[name]})
                         .range(node.from, node.to));
          }
          if (name === 'InlineCode') code.push([node.from, node.to]);
          return;
        }
        if (INLINE_MARKS.has(name) ||
            (name === 'CodeMark' && node.node.parent?.name === 'InlineCode')) {
          if (!isActive(node.from)) hide(node.from, node.to);
          return;
        }
        if (name === 'FencedCode') {
          linesClass(node.from, node.to, 'cm-lp-codeblock');
          code.push([node.from, node.to]);
          if (!isActive(node.from, node.to)) {
            lineClass(node.from, 'cm-lp-fence');
            lineClass(node.to, 'cm-lp-fence');
          }
          return false;
        }
        if (name === 'Blockquote') {
          linesClass(node.from, node.to, 'cm-lp-quote');
          return;
        }
        if (name === 'QuoteMark') {
          if (!isActive(node.from)) hide(node.from, node.to, true);
          return;
        }
        if (name === 'HorizontalRule') {
          if (!isActive(node.from)) {
            lineClass(node.from, 'cm-lp-hr');
            hide(node.from, node.to);
          }
          return;
        }
        if (name === 'ListMark') {
          const item = node.node.parent;
          const task = item?.getChild('Task');
          if (isActive(node.from)) return;
          if (task) {
            hide(node.from, node.to, true);
          } else if (item?.parent?.name === 'BulletList') {
            out.push(bullet.range(node.from, node.to));
          }
          return;
        }
        if (name === 'TaskMarker') {
          if (!isActive(node.from)) {
            const checked = /x/i.test(doc.sliceString(node.from, node.to));
            out.push(Decoration.replace({
              widget: new CheckboxWidget(checked, node.from),
            }).range(node.from, node.to));
            if (checked) {
              const line = doc.lineAt(node.from);
              if (node.to + 1 < line.to) {
                out.push(Decoration.mark({class: 'cm-lp-done'})
                             .range(node.to + 1, line.to));
              }
            }
          }
          return;
        }
        if (name === 'Link' || name === 'Image') {
          link(node.node);
          return false;
        }
        if (name === 'URL' && node.node.parent?.name !== 'Link') {
          // Autolinks and bare URLs.
          const url = doc.sliceString(node.from, node.to);
          out.push(Decoration.mark({
            class: 'cm-lp-link', attributes: {'data-href': url},
          }).range(node.from, node.to));
        }
      },
    });

    // [text](url): just "text", styled as a link, away from the cursor.
    function link(node) {
      const marks = node.getChildren('LinkMark');
      const url = node.getChild('URL');
      if (marks.length < 2 || !url) return;
      const textFrom = marks[0].to;
      const textTo = marks[1].from;
      const href = doc.sliceString(url.from, url.to);
      if (isActive(node.from) || textTo <= textFrom) {
        out.push(Decoration.mark({class: 'cm-lp-url'})
                     .range(url.from, url.to));
        return;
      }
      hide(node.from, textFrom);
      out.push(Decoration.mark({
        class: 'cm-lp-link', attributes: {'data-href': href, title: href},
      }).range(textFrom, textTo));
      hide(textTo, node.to);
    }

    // ==highlight== and [[wiki links]], which CommonMark doesn't know.
    const text = doc.sliceString(from, to);
    const inCode = pos => code.some(([a, b]) => pos >= a && pos < b);
    for (const m of text.matchAll(/==([^=\n]+)==|\[\[([^\]\n|]+)(?:\|([^\]\n]+))?\]\]/g)) {
      const start = from + m.index;
      const end = start + m[0].length;
      if (inCode(start)) continue;
      const editing = isActive(start);
      if (m[1] !== undefined) {
        out.push(Decoration.mark({class: 'cm-lp-mark'})
                     .range(start + 2, end - 2));
        if (!editing) {
          hide(start, start + 2);
          hide(end - 2, end);
        }
      } else {
        const name = m[2].trim();
        const label = m[3];
        const labelFrom = label ? end - 2 - label.length : start + 2;
        const labelTo = label ? end - 2 : start + 2 + m[2].length;
        out.push(Decoration.mark({
          class: 'cm-lp-wiki', attributes: {'data-wiki': name, title: name},
        }).range(labelFrom, labelTo));
        if (!editing) {
          hide(start, labelFrom);
          hide(labelTo, end);
        }
      }
    }
  }
  return Decoration.set(out, true);
}

const plugin = ViewPlugin.fromClass(class {
  constructor(view) {
    this.decorations = build(view);
  }
  update(update) {
    if (update.docChanged || update.viewportChanged || update.selectionSet ||
        update.focusChanged) {
      this.decorations = build(update.view);
    }
  }
}, {decorations: v => v.decorations});

// `onLink(href)` and `onWiki(name)` run when rendered links are clicked.
export function livePreview({onLink, onWiki}) {
  return [
    plugin,
    EditorView.domEventHandlers({
      mousedown(event) {
        const target = event.target.closest?.('[data-href],[data-wiki]');
        if (!target || event.button !== 0 || event.shiftKey) return false;
        event.preventDefault();
        if (target.dataset.wiki) {
          onWiki(target.dataset.wiki);
        } else {
          onLink(target.dataset.href);
        }
        return true;
      },
    }),
  ];
}
