// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/notes/notes_ui.h"

#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/values.h"
#include "brave/lunar/browser/archive/lunar_notes_service.h"
#include "brave/lunar/browser/archive/lunar_notes_service_factory.h"
#include "brave/lunar/browser/notes/resources/grit/lunar_notes_resources.h"
#include "brave/lunar/browser/notes/resources/grit/lunar_notes_resources_map.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/select_file_policy/chrome_select_file_policy.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/webui/webui_embedding_context.h"
#include "components/grit/brave_components_strings.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/common/referrer.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "ui/shell_dialogs/select_file_dialog.h"
#include "ui/shell_dialogs/selected_file_info.h"
#include "ui/base/page_transition_types.h"
#include "ui/webui/webui_util.h"
#include "url/gurl.h"

namespace lunar {

namespace {

// Shows `url` (a chrome://notes address) in the middle of `browser`: in the
// active tab if it's a note, else in another note tab, else in a new tab.
void ShowNote(BrowserWindowInterface* browser, const GURL& url) {
  TabStripModel* model = browser->GetTabStripModel();
  auto is_note = [](tabs::TabInterface* tab) {
    return tab && tab->GetContents() &&
           tab->GetContents()->GetLastCommittedURL().host() == kNotesHost &&
           tab->GetContents()->GetLastCommittedURL().SchemeIs(
               content::kChromeUIScheme);
  };
  tabs::TabInterface* target = model->GetActiveTab();
  if (!is_note(target)) {
    target = nullptr;
    for (int i = 0; i < model->count(); ++i) {
      if (is_note(model->GetTabAtIndex(i))) {
        target = model->GetTabAtIndex(i);
        break;
      }
    }
  }
  if (!target) {
    NavigateParams params(browser, url, ui::PAGE_TRANSITION_LINK);
    params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
    Navigate(&params);
    return;
  }
  model->ActivateTabAt(model->GetIndexOfTab(target));
  target->GetContents()->GetController().LoadURL(
      url, content::Referrer(), ui::PAGE_TRANSITION_LINK, std::string());
}

class NotesHandler : public content::WebUIMessageHandler,
                     public ui::SelectFileDialog::Listener {
 public:
  explicit NotesHandler(NotesService* notes) : notes_(notes) {}
  NotesHandler(const NotesHandler&) = delete;
  NotesHandler& operator=(const NotesHandler&) = delete;
  ~NotesHandler() override {
    if (dialog_) {
      dialog_->ListenerDestroyed();
    }
  }

  // content::WebUIMessageHandler:
  void RegisterMessages() override {
    web_ui()->RegisterMessageCallback(
        "notes", base::BindRepeating(&NotesHandler::HandleNotes,
                                     base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "chooseFolder", base::BindRepeating(&NotesHandler::HandleChooseFolder,
                                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "closePanel", base::BindRepeating(&NotesHandler::HandleClosePanel,
                                          base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "openNote", base::BindRepeating(&NotesHandler::HandleOpenNote,
                                        base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "resetFolder", base::BindRepeating(&NotesHandler::HandleResetFolder,
                                           base::Unretained(this)));
  }

  // ui::SelectFileDialog::Listener:
  void FileSelected(const ui::SelectedFileInfo& file, int index) override {
    dialog_.reset();
    notes_->SetFolder(file.path());
    ResolveFolder();
  }
  void FileSelectionCanceled() override {
    dialog_.reset();
    if (!folder_callback_.is_none()) {
      ResolveJavascriptCallback(folder_callback_, base::Value());
      folder_callback_ = base::Value();
    }
  }

 private:
  // [callbackId, method, ...arguments]
  void HandleNotes(const base::ListValue& args) {
    if (args.size() < 2 || !args[1].is_string()) {
      return;
    }
    AllowJavascript();
    base::ListValue rest;
    for (size_t i = 2; i < args.size(); ++i) {
      rest.Append(args[i].Clone());
    }
    notes_->Call(args[1].GetString(), std::move(rest),
                 base::BindOnce(&NotesHandler::Reply,
                                weak_factory_.GetWeakPtr(), args[0].Clone()));
  }

  void HandleChooseFolder(const base::ListValue& args) {
    if (args.empty() || dialog_) {
      return;
    }
    AllowJavascript();
    folder_callback_ = args[0].Clone();
    content::WebContents* contents = web_ui()->GetWebContents();
    dialog_ = ui::SelectFileDialog::Create(
        this, std::make_unique<ChromeSelectFilePolicy>(contents));
    dialog_->SelectFile(ui::SelectFileDialog::SELECT_FOLDER,
                        u"Choose a folder for your notes", notes_->folder(),
                        nullptr, 0, base::FilePath::StringType(),
                        contents->GetTopLevelNativeWindow());
  }

  // Closes the side panel (chrome://notes-panel only).
  void HandleClosePanel(const base::ListValue& args);

  // [path, line?]: shows the note in the middle of this window.
  void HandleOpenNote(const base::ListValue& args) {
    if (args.empty() || !args[0].is_string()) {
      return;
    }
    BrowserWindowInterface* browser =
        webui::GetBrowserWindowInterface(web_ui()->GetWebContents());
    if (!browser) {
      return;
    }
    std::string url = base::StrCat(
        {kNotesURL, "?open=",
         base::EscapeQueryParamValue(args[0].GetString(), /*use_plus=*/false)});
    if (args.size() > 1 && args[1].is_int() && args[1].GetInt() > 0) {
      base::StrAppend(&url, {"&line=", base::NumberToString(args[1].GetInt())});
    }
    ShowNote(browser, GURL(url));
  }

  void HandleResetFolder(const base::ListValue& args) {
    if (args.empty()) {
      return;
    }
    AllowJavascript();
    folder_callback_ = args[0].Clone();
    notes_->SetFolder(base::FilePath());
    ResolveFolder();
  }

  void ResolveFolder() {
    if (folder_callback_.is_none()) {
      return;
    }
    ResolveJavascriptCallback(
        folder_callback_,
        base::Value(base::DictValue().Set("folder",
                                          notes_->folder().AsUTF8Unsafe())));
    folder_callback_ = base::Value();
  }

  void Reply(base::Value callback_id, base::Value result) {
    if (IsJavascriptAllowed()) {
      ResolveJavascriptCallback(callback_id, result);
    }
  }

  raw_ptr<NotesService> notes_;
  scoped_refptr<ui::SelectFileDialog> dialog_;
  base::Value folder_callback_;
  base::WeakPtrFactory<NotesHandler> weak_factory_{this};
};

void SetUp(content::WebUI* web_ui, const char* host, int default_resource) {
  Profile* profile = Profile::FromWebUI(web_ui);
  content::WebUIDataSource* source =
      content::WebUIDataSource::CreateAndAdd(profile, host);
  webui::SetupWebUIDataSource(source, kLunarNotesResources, default_resource);
  if (NotesService* notes = NotesServiceFactory::GetForBrowserContext(profile)) {
    web_ui->AddMessageHandler(std::make_unique<NotesHandler>(notes));
  }
}

void NotesHandler::HandleClosePanel(const base::ListValue& args) {
  auto* panel = web_ui()->GetController()->GetAs<NotesPanelUI>();
  if (panel && panel->embedder()) {
    panel->embedder()->CloseUI();
  }
}

}  // namespace

NotesUI::NotesUI(content::WebUI* web_ui) : content::WebUIController(web_ui) {
  SetUp(web_ui, kNotesHost, IDR_LUNAR_NOTES_NOTES_HTML);
}

NotesUI::~NotesUI() = default;

NotesPanelUI::NotesPanelUI(content::WebUI* web_ui)
    : TopChromeWebUIController(web_ui, /*enable_chrome_send=*/true) {
  SetUp(web_ui, kNotesPanelHost, IDR_LUNAR_NOTES_PANEL_HTML);
}

NotesPanelUI::~NotesPanelUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(NotesPanelUI)

NotesPanelUIConfig::NotesPanelUIConfig()
    : DefaultTopChromeWebUIConfig(content::kChromeUIScheme, kNotesPanelHost) {}

bool NotesPanelUIConfig::IsWebUIEnabled(
    content::BrowserContext* browser_context) {
  return Profile::FromBrowserContext(browser_context)->IsRegularProfile();
}

NotesUIConfig::NotesUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kNotesHost) {}

bool NotesUIConfig::IsWebUIEnabled(content::BrowserContext* browser_context) {
  // Not in private, Tor or guest windows.
  return Profile::FromBrowserContext(browser_context)->IsRegularProfile();
}

}  // namespace lunar
