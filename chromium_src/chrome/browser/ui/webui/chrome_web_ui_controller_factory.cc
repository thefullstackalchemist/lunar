/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "chrome/browser/ui/webui/chrome_web_ui_controller_factory.h"

#include "brave/browser/ui/webui/brave_web_ui_controller_factory.h"
#include "content/public/common/url_constants.h"

#define IsWebUIAllowedToMakeNetworkRequests \
  IsWebUIAllowedToMakeNetworkRequests_ChromiumImpl
#include <chrome/browser/ui/webui/chrome_web_ui_controller_factory.cc>
#undef IsWebUIAllowedToMakeNetworkRequests

// static
bool ChromeWebUIControllerFactory::IsWebUIAllowedToMakeNetworkRequests(
    const url::Origin& origin) {
  // Lunar: chrome://rover talks to Rover's process on 127.0.0.1; its CSP
  // allows no other host.
  return (origin.scheme() == content::kChromeUIScheme &&
          origin.host() == "rover") ||
         IsWebUIAllowedToMakeNetworkRequests_ChromiumImpl(origin);
}
