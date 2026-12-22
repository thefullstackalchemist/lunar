// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_CHROMIUM_SRC_CHROME_BROWSER_UI_WEBUI_CHROME_WEB_UI_CONTROLLER_FACTORY_H_
#define BRAVE_CHROMIUM_SRC_CHROME_BROWSER_UI_WEBUI_CHROME_WEB_UI_CONTROLLER_FACTORY_H_

// Lunar: wraps IsWebUIAllowedToMakeNetworkRequests() to allow chrome://rover.
#define IsWebUIAllowedToMakeNetworkRequests(...)                       \
  IsWebUIAllowedToMakeNetworkRequests_ChromiumImpl(__VA_ARGS__);       \
  static bool IsWebUIAllowedToMakeNetworkRequests(__VA_ARGS__)

#include <chrome/browser/ui/webui/chrome_web_ui_controller_factory.h>  // IWYU pragma: export

#undef IsWebUIAllowedToMakeNetworkRequests

#endif  // BRAVE_CHROMIUM_SRC_CHROME_BROWSER_UI_WEBUI_CHROME_WEB_UI_CONTROLLER_FACTORY_H_
