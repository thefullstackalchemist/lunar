// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_NOTES_NOTES_UI_H_
#define BRAVE_LUNAR_BROWSER_NOTES_NOTES_UI_H_

#include <string_view>

#include "chrome/browser/ui/webui/top_chrome/top_chrome_web_ui_controller.h"
#include "chrome/browser/ui/webui/top_chrome/top_chrome_webui_config.h"
#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"
#include "content/public/common/url_constants.h"

namespace content {
class BrowserContext;
class WebUI;
}  // namespace content

namespace lunar {

inline constexpr char kNotesHost[] = "notes";
inline constexpr char kNotesURL[] = "chrome://notes/";
inline constexpr char kNotesPanelHost[] = "notes-panel";
inline constexpr char kNotesPanelURL[] = "chrome://notes-panel/";

// chrome://notes: one note, in the middle of the window. Notes are picked in
// the side panel (chrome://notes-panel), so browser tabs are the note tabs.
class NotesUI : public content::WebUIController {
 public:
  explicit NotesUI(content::WebUI* web_ui);
  NotesUI(const NotesUI&) = delete;
  NotesUI& operator=(const NotesUI&) = delete;
  ~NotesUI() override;
};

class NotesUIConfig : public content::DefaultWebUIConfig<NotesUI> {
 public:
  NotesUIConfig();

  // content::WebUIConfig:
  bool IsWebUIEnabled(content::BrowserContext* browser_context) override;
};

// chrome://notes-panel: the notes tree, in the side panel.
class NotesPanelUI : public TopChromeWebUIController {
 public:
  explicit NotesPanelUI(content::WebUI* web_ui);
  NotesPanelUI(const NotesPanelUI&) = delete;
  NotesPanelUI& operator=(const NotesPanelUI&) = delete;
  ~NotesPanelUI() override;

  // Notes takes Playlist's (compiled out) side panel slot, and names must be
  // listed in tools/metrics/histograms.
  static constexpr std::string_view GetWebUIName() { return "PlaylistPanel"; }

 private:
  WEB_UI_CONTROLLER_TYPE_DECL();
};

class NotesPanelUIConfig : public DefaultTopChromeWebUIConfig<NotesPanelUI> {
 public:
  NotesPanelUIConfig();

  // DefaultTopChromeWebUIConfig:
  bool IsWebUIEnabled(content::BrowserContext* browser_context) override;
};

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_NOTES_NOTES_UI_H_
