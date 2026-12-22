// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/rover/rover_ui.h"

#include <memory>
#include <string>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "brave/lunar/browser/mcp/lunar_mcp_server.h"
#include "brave/lunar/browser/rover/resources/grit/lunar_rover_resources.h"
#include "brave/lunar/browser/rover/resources/grit/lunar_rover_resources_map.h"
#include "brave/lunar/browser/rover/rover_agent.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "ui/webui/webui_util.h"
#include "url/gurl.h"

namespace lunar {

namespace {

constexpr size_t kMaxBlockedSites = 500;

// The site part of what the user typed ("https://www.x.com/a" -> "x.com"),
// or empty if it isn't one.
std::string SiteFrom(const std::string& input) {
  std::string text(base::TrimWhitespaceASCII(input, base::TRIM_ALL));
  if (text.find("://") == std::string::npos) {
    text = "https://" + text;
  }
  const GURL url(text);
  if (!url.is_valid() || !url.has_host()) {
    return std::string();
  }
  std::string host = base::ToLowerASCII(url.host());
  if (host.starts_with("www.")) {
    host = host.substr(4);
  }
  return host;
}

// The profile's data rules. The page sets them here, in the browser, so Rover
// can't change them: it only reads them (get_data_rules over MCP).
class DataRulesHandler : public content::WebUIMessageHandler {
 public:
  explicit DataRulesHandler(Profile* profile) : profile_(profile) {}

  // content::WebUIMessageHandler:
  void RegisterMessages() override {
    web_ui()->RegisterMessageCallback(
        "setAllowCloudAI",
        base::BindRepeating(&DataRulesHandler::SetAllowCloudAI,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "closePanel", base::BindRepeating(&DataRulesHandler::ClosePanel,
                                          base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "setBlockedSites",
        base::BindRepeating(&DataRulesHandler::SetBlockedSites,
                            base::Unretained(this)));
  }

 private:
  void ClosePanel(const base::ListValue& args) {
    auto* rover = web_ui()->GetController()->GetAs<RoverUI>();
    if (rover && rover->embedder()) {
      rover->embedder()->CloseUI();
    }
  }

  void SetAllowCloudAI(const base::ListValue& args) {
    if (args.size() == 1 && args[0].is_bool()) {
      profile_->GetPrefs()->SetBoolean(kAllowCloudAIPref, args[0].GetBool());
    }
  }

  void SetBlockedSites(const base::ListValue& args) {
    if (args.size() != 1 || !args[0].is_list()) {
      return;
    }
    ScopedListPrefUpdate update(profile_->GetPrefs(), kBlockedSitesPref);
    update->clear();
    for (const auto& entry : args[0].GetList()) {
      if (!entry.is_string() || update->size() >= kMaxBlockedSites) {
        continue;
      }
      std::string site = SiteFrom(entry.GetString());
      if (!site.empty() && !update->contains(site)) {
        update->Append(std::move(site));
      }
    }
  }

  raw_ptr<Profile> profile_;
};

// The panel's requests to Rover: chrome.send("rover", [callbackId, method,
// argument]), answered with the result or an error message.
class RoverHandler : public content::WebUIMessageHandler {
 public:
  explicit RoverHandler(Profile* profile) : profile_(profile) {}

  // content::WebUIMessageHandler:
  void RegisterMessages() override {
    web_ui()->RegisterMessageCallback(
        "rover",
        base::BindRepeating(&RoverHandler::Handle, base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "setRoverModels",
        base::BindRepeating(&RoverHandler::SetModels, base::Unretained(this)));
  }

 private:
  void Handle(const base::ListValue& args) {
    AllowJavascript();
    if (args.size() < 2 || !args[0].is_string() || !args[1].is_string()) {
      return;
    }
    const std::string callback_id = args[0].GetString();
    const std::string& method = args[1].GetString();
    const base::Value* arg = args.size() > 2 ? &args[2] : nullptr;
    Rover* rover = Rover::For(profile_);
    Rover::Reply reply = base::BindOnce(
        &RoverHandler::Respond, weak_factory_.GetWeakPtr(), callback_id);
    if (method == "state") {
      rover->GetState(std::move(reply));
    } else if (method == "chat" && arg && arg->is_string() &&
               !base::TrimWhitespaceASCII(arg->GetString(), base::TRIM_ALL)
                    .empty()) {
      rover->Chat(std::string(base::TrimWhitespaceASCII(arg->GetString(),
                                                        base::TRIM_ALL)),
                  std::move(reply));
    } else if (method == "confirm") {
      rover->Confirm(arg && arg->is_bool() && arg->GetBool(), std::move(reply));
    } else if (method == "tidy") {
      rover->Tidy(std::move(reply));
    } else if (method == "learn") {
      rover->Learn(std::move(reply));
    } else if (method == "new") {
      rover->NewChat(std::move(reply));
    } else if (method == "forget" && arg && arg->is_string()) {
      rover->ForgetFact(arg->GetString(), std::move(reply));
    } else {
      std::move(reply).Run(base::unexpected("Unknown request."));
    }
  }

  void Respond(const std::string& callback_id,
               base::expected<base::DictValue, std::string> result) {
    if (!IsJavascriptAllowed()) {
      return;
    }
    if (result.has_value()) {
      ResolveJavascriptCallback(base::Value(callback_id),
                                base::Value(std::move(result.value())));
    } else {
      RejectJavascriptCallback(base::Value(callback_id),
                               base::Value(result.error()));
    }
  }

  // {ollamaModel, openRouterModel, openRouterKey}: an empty key keeps the
  // saved one; "-" removes it.
  void SetModels(const base::ListValue& args) {
    const base::DictValue* models =
        args.size() == 1 ? args[0].GetIfDict() : nullptr;
    if (!models) {
      return;
    }
    PrefService* prefs = profile_->GetPrefs();
    auto set = [&](const char* key, const char* pref) {
      const std::string* value = models->FindString(key);
      if (value && !base::TrimWhitespaceASCII(*value, base::TRIM_ALL).empty()) {
        prefs->SetString(pref, std::string(base::TrimWhitespaceASCII(
                                   *value, base::TRIM_ALL)));
      }
    };
    set("ollamaModel", kRoverOllamaModelPref);
    set("openRouterModel", kRoverOpenRouterModelPref);
    if (const std::string* key = models->FindString("openRouterKey")) {
      if (*key == "-") {
        prefs->ClearPref(kRoverOpenRouterKeyPref);
      } else {
        set("openRouterKey", kRoverOpenRouterKeyPref);
      }
    }
  }

  raw_ptr<Profile> profile_;
  base::WeakPtrFactory<RoverHandler> weak_factory_{this};
};

}  // namespace

// chrome.send carries Rover's requests, the data rules and the close button.
RoverUI::RoverUI(content::WebUI* web_ui)
    : TopChromeWebUIController(web_ui, /*enable_chrome_send=*/true) {
  Profile* profile = Profile::FromWebUI(web_ui);
  content::WebUIDataSource* source =
      content::WebUIDataSource::CreateAndAdd(profile, kRoverHost);
  webui::SetupWebUIDataSource(source, kLunarRoverResources,
                              IDR_LUNAR_ROVER_ROVER_HTML);
  source->AddString("ollamaModel",
                    profile->GetPrefs()->GetString(kRoverOllamaModelPref));
  source->AddString("openRouterModel",
                    profile->GetPrefs()->GetString(kRoverOpenRouterModelPref));
  source->AddBoolean(
      "openRouterKeySet",
      !profile->GetPrefs()->GetString(kRoverOpenRouterKeyPref).empty());
  source->AddBoolean("allowCloudAI",
                     profile->GetPrefs()->GetBoolean(kAllowCloudAIPref));
  std::string blocked;
  for (const base::Value& site :
       profile->GetPrefs()->GetList(kBlockedSitesPref)) {
    if (site.is_string()) {
      blocked += site.GetString() + "\n";
    }
  }
  source->AddString("blockedSites", blocked);
  source->UseStringsJs();
  web_ui->AddMessageHandler(std::make_unique<DataRulesHandler>(profile));
  web_ui->AddMessageHandler(std::make_unique<RoverHandler>(profile));
}

RoverUI::~RoverUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(RoverUI)

RoverUIConfig::RoverUIConfig()
    : DefaultTopChromeWebUIConfig(content::kChromeUIScheme, kRoverHost) {}

bool RoverUIConfig::IsWebUIEnabled(content::BrowserContext* browser_context) {
  // Not in private, Tor or guest windows.
  return Profile::FromBrowserContext(browser_context)->IsRegularProfile();
}

}  // namespace lunar
