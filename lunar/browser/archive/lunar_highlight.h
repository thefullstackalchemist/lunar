// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_HIGHLIGHT_H_
#define BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_HIGHLIGHT_H_

namespace content {
class RenderFrameHost;
class WebContents;
struct ContextMenuParams;
}  // namespace content

namespace ui {
class SimpleMenuModel;
}

namespace lunar {

inline constexpr int kCommandHighlight = 56901;

// Adds "Highlight" after "Copy" for text selected on a web page.
void MaybeAddHighlightItem(ui::SimpleMenuModel* menu,
                           const content::ContextMenuParams& params,
                           content::RenderFrameHost* frame);

// Highlights the selection in `frame` and adds it to the page's note.
void HighlightSelection(content::RenderFrameHost* frame);

// Draws the page's saved highlights. They're drawn with the CSS Custom
// Highlight API, so the page's own markup is never touched.
void DrawHighlights(content::WebContents* contents);

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_HIGHLIGHT_H_
