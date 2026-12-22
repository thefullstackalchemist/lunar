// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/rover/rover_side_panel.h"

#include <utility>

#include "base/functional/callback_helpers.h"
#include "brave/lunar/browser/rover/rover_ui.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/views/side_panel/side_panel_web_ui_view.h"
#include "chrome/browser/ui/webui/top_chrome/webui_contents_wrapper.h"
#include "components/grit/brave_components_strings.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "url/gurl.h"

using SidePanelWebUIViewT_RoverUI = SidePanelWebUIViewT<lunar::RoverUI>;
BEGIN_TEMPLATE_METADATA(SidePanelWebUIViewT_RoverUI, SidePanelWebUIViewT)
END_METADATA

namespace lunar {

std::unique_ptr<views::View> CreateRoverSidePanelView(
    Profile* profile,
    SidePanelEntryScope& scope) {
  auto view = std::make_unique<SidePanelWebUIViewT<RoverUI>>(
      scope, base::RepeatingClosure(), base::RepeatingClosure(),
      std::make_unique<WebUIContentsWrapperT<RoverUI>>(
          GURL(kRoverURL), profile, IDS_CHAT_UI_TITLE,
          /*esc_closes_ui=*/false));
  view->ShowUI();
  return view;
}

}  // namespace lunar
