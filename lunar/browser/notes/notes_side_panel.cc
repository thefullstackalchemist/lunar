// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/notes/notes_side_panel.h"

#include <utility>

#include "base/functional/callback_helpers.h"
#include "brave/lunar/browser/notes/notes_ui.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/views/side_panel/side_panel_web_ui_view.h"
#include "chrome/browser/ui/webui/top_chrome/webui_contents_wrapper.h"
#include "components/grit/brave_components_strings.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "url/gurl.h"

using SidePanelWebUIViewT_NotesPanelUI =
    SidePanelWebUIViewT<lunar::NotesPanelUI>;
BEGIN_TEMPLATE_METADATA(SidePanelWebUIViewT_NotesPanelUI, SidePanelWebUIViewT)
END_METADATA

namespace lunar {

std::unique_ptr<views::View> CreateNotesSidePanelView(
    Profile* profile,
    SidePanelEntryScope& scope) {
  // The title is only for the task manager; Notes reuses Playlist's.
  auto view = std::make_unique<SidePanelWebUIViewT<NotesPanelUI>>(
      scope, base::RepeatingClosure(), base::RepeatingClosure(),
      std::make_unique<WebUIContentsWrapperT<NotesPanelUI>>(
          GURL(kNotesPanelURL), profile, IDS_SIDEBAR_PLAYLIST_ITEM_TITLE,
          /*esc_closes_ui=*/false));
  view->ShowUI();
  return view;
}

}  // namespace lunar
