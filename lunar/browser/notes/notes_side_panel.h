// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_NOTES_NOTES_SIDE_PANEL_H_
#define BRAVE_LUNAR_BROWSER_NOTES_NOTES_SIDE_PANEL_H_

#include <memory>

class Profile;
class SidePanelEntryScope;

namespace views {
class View;
}  // namespace views

namespace lunar {

// Rover's side panel: chrome://rover, in the AI chat slot that Leo (compiled
// out in Lunar) would use.
std::unique_ptr<views::View> CreateNotesSidePanelView(
    Profile* profile,
    SidePanelEntryScope& scope);

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_NOTES_NOTES_SIDE_PANEL_H_
