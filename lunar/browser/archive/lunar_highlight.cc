// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/archive/lunar_highlight.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "brave/lunar/browser/archive/lunar_notes_service.h"
#include "brave/lunar/browser/archive/lunar_notes_service_factory.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "content/public/browser/context_menu_params.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "ui/menus/simple_menu_model.h"
#include "url/gurl.h"

namespace lunar {

namespace {

// Shared by both scripts. Text is matched with whitespace removed and case
// folded, so line breaks, block boundaries and inline tags don't matter.
constexpr char16_t kPrelude[] = uR"(
const NAME = 'lunar-highlight';
const SKIP = new Set(['SCRIPT', 'STYLE', 'NOSCRIPT', 'TEMPLATE', 'TEXTAREA',
                      'INPUT', 'SELECT', 'OPTION']);
const isSpace = c => c === 32 || (c >= 9 && c <= 13) || c === 160 ||
                     c === 0x200b || c === 0x2028 || c === 0x2029;
const fold = s => {
  let out = '';
  for (let i = 0; i < s.length; i++) {
    if (!isSpace(s.charCodeAt(i))) out += s[i].toLowerCase()[0];
  }
  return out;
};
// The page's folded text, and where each character came from.
const index = () => {
  const root = document.body || document.documentElement;
  const parts = [], nodes = [], offsets = [];
  const walker = document.createTreeWalker(root, NodeFilter.SHOW_TEXT, {
    acceptNode: n => n.parentElement && !SKIP.has(n.parentElement.tagName) ?
        NodeFilter.FILTER_ACCEPT : NodeFilter.FILTER_REJECT,
  });
  for (let n; (n = walker.nextNode());) {
    const s = n.data;
    for (let i = 0; i < s.length; i++) {
      if (isSpace(s.charCodeAt(i))) continue;
      parts.push(s[i].toLowerCase()[0]);
      nodes.push(n);
      offsets.push(i);
    }
  }
  return {text: parts.join(''), nodes, offsets};
};
const rangeOf = (ix, from, to) => {
  const r = document.createRange();
  r.setStart(ix.nodes[from], ix.offsets[from]);
  r.setEnd(ix.nodes[to - 1], ix.offsets[to - 1] + 1);
  return r;
};
const registry = () => {
  if (!window.CSS || !CSS.highlights || !window.Highlight) return null;
  let h = CSS.highlights.get(NAME);
  if (!h) {
    h = new Highlight();
    CSS.highlights.set(NAME, h);
  }
  if (!document.getElementById(NAME)) {
    const style = document.createElement('style');
    style.id = NAME;
    style.textContent = '::highlight(' + NAME + ') {' +
        'background-color: rgba(255, 210, 90, 0.55); color: inherit; }';
    (document.head || document.documentElement).appendChild(style);
  }
  return h;
};
)";

// Reads the selection: the quote, a text-fragment directive that finds it
// again, and the page title. Draws it straight away.
constexpr char16_t kCapture[] = uR"(
const sel = getSelection();
if (!sel || sel.rangeCount === 0 || sel.isCollapsed) return null;
const range = sel.getRangeAt(0).cloneRange();
const quote = sel.toString().replace(/\r/g, '').split('\n')
    .map(l => l.replace(/\s+/g, ' ').trim()).join('\n')
    .replace(/\n{3,}/g, '\n\n').trim();
const flat = quote.replace(/\s+/g, ' ');
if (!flat) return null;
// Encoded for a #:~:text= directive, where - , & and brackets mean things.
const enc = s => encodeURIComponent(s).replace(/[-!'()*~]/g,
    c => '%' + c.charCodeAt(0).toString(16).toUpperCase());
const words = flat.split(' ');
let start = flat, end = '';
if (words.length > 12) {
  start = words.slice(0, 5).join(' ');
  end = words.slice(-5).join(' ');
}
let directive = enc(start) + (end ? ',' + enc(end) : '');
// Context only when the start text appears more than once.
const ix = index();
const first = ix.text.indexOf(fold(start));
if (first >= 0 && ix.text.indexOf(fold(start), first + 1) >= 0) {
  const block = n => (n.nodeType === 1 ? n : n.parentElement)?.closest(
      'p,li,dd,dt,td,th,blockquote,pre,h1,h2,h3,h4,h5,h6,figcaption,' +
      'div,section,article') || document.body;
  const before = document.createRange();
  before.selectNodeContents(block(range.startContainer));
  before.setEnd(range.startContainer, range.startOffset);
  const after = document.createRange();
  after.selectNodeContents(block(range.endContainer));
  after.setStart(range.endContainer, range.endOffset);
  const pre = before.toString().replace(/\s+/g, ' ').trim()
      .split(' ').slice(-3).join(' ');
  const suf = after.toString().replace(/\s+/g, ' ').trim()
      .split(' ').slice(0, 3).join(' ');
  if (pre) directive = enc(pre) + '-,' + directive;
  if (suf) directive += ',-' + enc(suf);
}
const h = registry();
if (h) {
  h.add(range);
  sel.removeAllRanges();
}
return {quote, directive, title: document.title || ''};
)";

// Draws `list`, the page's directives. Returns how many it found.
constexpr char16_t kDraw[] = uR"(
const h = registry();
if (!h) return 0;
h.clear();
const ix = index();
let found = 0;
for (const d of list) {
  const raw = d.split(',');
  let pre = '', suf = '';
  if (raw.length > 1 && raw[0].endsWith('-')) pre = raw.shift().slice(0, -1);
  if (raw.length > 1 && raw[raw.length - 1].startsWith('-')) {
    suf = raw.pop().slice(1);
  }
  let parts;
  try {
    parts = [pre, suf, ...raw].map(decodeURIComponent).map(fold);
  } catch {
    continue;
  }
  const [fp, fs, fstart, fend = ''] = parts;
  if (!fstart) continue;
  let best = -1, bestEnd = -1;
  for (let at = ix.text.indexOf(fstart); at >= 0;
       at = ix.text.indexOf(fstart, at + 1)) {
    let stop = at + fstart.length;
    if (fend) {
      const e = ix.text.indexOf(fend, stop);
      if (e < 0) break;
      stop = e + fend.length;
    }
    if (best < 0) {
      best = at;
      bestEnd = stop;
    }
    if ((!fp || ix.text.slice(Math.max(0, at - fp.length), at) === fp) &&
        (!fs || ix.text.startsWith(fs, stop))) {
      best = at;
      bestEnd = stop;
      break;
    }
  }
  if (best >= 0) {
    h.add(rangeOf(ix, best, bestEnd));
    found++;
  }
}
return found;
)";

NotesService* NotesFor(content::WebContents* contents) {
  return contents ? NotesServiceFactory::GetForBrowserContext(
                        contents->GetBrowserContext())
                  : nullptr;
}

void OnCaptured(base::WeakPtr<content::WebContents> contents,
                GURL page,
                base::Value result) {
  NotesService* notes = NotesFor(contents.get());
  const base::DictValue* fields = result.GetIfDict();
  if (!notes || !fields) {
    return;
  }
  const std::string* quote = fields->FindString("quote");
  const std::string* directive = fields->FindString("directive");
  const std::string* title = fields->FindString("title");
  if (!quote || !directive || !title) {
    return;
  }
  notes->AddHighlight(page, *title, *quote, *directive,
                      base::BindOnce([](bool saved) {
                        LOG_IF(ERROR, !saved) << "Lunar: highlight not saved";
                      }));
}

void OnHighlights(base::WeakPtr<content::WebContents> contents,
                  GURL page,
                  std::vector<std::string> directives) {
  if (directives.empty() || !contents ||
      contents->GetLastCommittedURL().GetWithoutRef() !=
          page.GetWithoutRef()) {
    return;
  }
  content::RenderFrameHost* frame = contents->GetPrimaryMainFrame();
  if (!frame || !frame->IsRenderFrameLive()) {
    return;
  }
  base::ListValue list;
  for (std::string& directive : directives) {
    list.Append(std::move(directive));
  }
  const std::optional<std::string> json = base::WriteJson(list);
  if (!json) {
    return;
  }
  frame->ExecuteJavaScriptInIsolatedWorld(
      base::StrCat({u"(() => {", kPrelude, u"const list = ",
                    base::UTF8ToUTF16(*json), u";", kDraw, u"})()"}),
      content::RenderFrameHost::JavaScriptResultCallback(),
      ISOLATED_WORLD_ID_CHROME_INTERNAL);
}

}  // namespace

void MaybeAddHighlightItem(ui::SimpleMenuModel* menu,
                           const content::ContextMenuParams& params,
                           content::RenderFrameHost* frame) {
  if (params.selection_text.empty() || params.is_editable || !frame ||
      !frame->IsInPrimaryMainFrame() ||
      !frame->GetLastCommittedURL().SchemeIsHTTPOrHTTPS() ||
      !NotesServiceFactory::GetForBrowserContext(
          frame->GetBrowserContext())) {
    return;
  }
  const std::optional<size_t> copy =
      menu->GetIndexOfCommandId(IDC_CONTENT_CONTEXT_COPY);
  if (copy) {
    menu->InsertItemAt(*copy + 1, kCommandHighlight, u"Highlight");
  } else {
    menu->AddItem(kCommandHighlight, u"Highlight");
  }
}

void HighlightSelection(content::RenderFrameHost* frame) {
  if (!frame || !frame->IsRenderFrameLive()) {
    return;
  }
  content::WebContents* contents =
      content::WebContents::FromRenderFrameHost(frame);
  if (!NotesFor(contents)) {
    return;
  }
  frame->ExecuteJavaScriptInIsolatedWorld(
      base::StrCat({u"(() => {", kPrelude, kCapture, u"})()"}),
      base::BindOnce(&OnCaptured, contents->GetWeakPtr(),
                     frame->GetLastCommittedURL()),
      ISOLATED_WORLD_ID_CHROME_INTERNAL);
}

void DrawHighlights(content::WebContents* contents) {
  NotesService* notes = NotesFor(contents);
  const GURL& page = contents ? contents->GetLastCommittedURL() : GURL();
  if (!notes || !page.SchemeIsHTTPOrHTTPS()) {
    return;
  }
  notes->Highlights(page,
                    base::BindOnce(&OnHighlights, contents->GetWeakPtr(), page));
}

}  // namespace lunar
