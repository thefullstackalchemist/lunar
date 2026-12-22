// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_CHROMIUM_SRC_CHROME_BROWSER_UI_BROWSER_WEB_CONTENTS_DELEGATE_BROWSER_WEB_CONTENTS_DELEGATE_H_
#define BRAVE_CHROMIUM_SRC_CHROME_BROWSER_UI_BROWSER_WEB_CONTENTS_DELEGATE_BROWSER_WEB_CONTENTS_DELEGATE_H_

// Included first so the rename below doesn't touch the base class.
#include "content/public/browser/web_contents_delegate.h"

// Lunar: keeps Chromium's version as ..._ChromiumImpl.
#define ShouldFocusLocationBarByDefault                         \
  ShouldFocusLocationBarByDefault_ChromiumImpl(                 \
      content::WebContents* source);                            \
  bool ShouldFocusLocationBarByDefault

#include <chrome/browser/ui/browser_web_contents_delegate/browser_web_contents_delegate.h>  // IWYU pragma: export

#undef ShouldFocusLocationBarByDefault

#endif  // BRAVE_CHROMIUM_SRC_CHROME_BROWSER_UI_BROWSER_WEB_CONTENTS_DELEGATE_BROWSER_WEB_CONTENTS_DELEGATE_H_
