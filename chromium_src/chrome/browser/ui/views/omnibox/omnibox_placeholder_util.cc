// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "chrome/browser/ui/views/omnibox/omnibox_placeholder_util.h"

#define ComputePlaceholderText ComputePlaceholderText_ChromiumImpl
#include <chrome/browser/ui/views/omnibox/omnibox_placeholder_util.cc>
#undef ComputePlaceholderText

namespace omnibox {

// Lunar: a plain "Search or type a URL" instead of naming the search engine.
void ComputePlaceholderText(
    OmniboxController& controller,
    std::u16string& out_placeholder_text,
    std::optional<std::u16string>& out_a11y_placeholder) {
  ComputePlaceholderText_ChromiumImpl(controller, out_placeholder_text,
                                      out_a11y_placeholder);
  const auto* default_provider =
      controller.client()->GetTemplateURLService()->GetDefaultSearchProvider();
  if (default_provider &&
      out_placeholder_text ==
          l10n_util::GetStringFUTF16(IDS_OMNIBOX_PLACEHOLDER_TEXT,
                                     default_provider->short_name())) {
    out_placeholder_text = u"Search or type a URL";
  }
}

}  // namespace omnibox
