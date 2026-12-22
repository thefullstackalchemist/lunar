// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_ROVER_ROVER_UI_H_
#define BRAVE_LUNAR_BROWSER_ROVER_ROVER_UI_H_

#include <string_view>

#include "chrome/browser/ui/webui/top_chrome/top_chrome_web_ui_controller.h"
#include "chrome/browser/ui/webui/top_chrome/top_chrome_webui_config.h"
#include "content/public/common/url_constants.h"

namespace content {
class BrowserContext;
class WebUI;
}  // namespace content

namespace lunar {

inline constexpr char kRoverHost[] = "rover";
inline constexpr char kRoverURL[] = "chrome://rover/";

// chrome://rover: Rover's chat, shown in the side panel.
class RoverUI : public TopChromeWebUIController {
 public:
  explicit RoverUI(content::WebUI* web_ui);
  RoverUI(const RoverUI&) = delete;
  RoverUI& operator=(const RoverUI&) = delete;
  ~RoverUI() override;

  // Leo's metrics name: Rover takes Leo's (compiled out) AI chat slot, and
  // names must be listed in tools/metrics/histograms.
  static constexpr std::string_view GetWebUIName() { return "AIChatPanel"; }

 private:
  WEB_UI_CONTROLLER_TYPE_DECL();
};

class RoverUIConfig : public DefaultTopChromeWebUIConfig<RoverUI> {
 public:
  RoverUIConfig();

  // DefaultTopChromeWebUIConfig:
  bool IsWebUIEnabled(content::BrowserContext* browser_context) override;
};

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_ROVER_ROVER_UI_H_
