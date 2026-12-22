// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { mangle } from 'lit_mangler'

// Lunar: the General profile (the "Default" directory) can't be deleted, so
// its card has no Delete item.
mangle(
  (root) => {
    const remove = Array.from(root.querySelectorAll('button')).find((button) =>
      button.outerHTML.includes('onRemoveButtonClick_'),
    )
    if (!remove) {
      throw new Error(`[Lunar] profile-card-menu: couldn't find Delete`)
    }
    // '?' isn't valid in setAttribute() names, so splice the Lit binding into
    // the markup. The template ships with the browser: nothing to sanitize.
    const openingTagNameEnd = remove.tagName.length + 1
    const outerHtml = remove.outerHTML
    // eslint-disable-next-line no-unsanitized/property
    remove.outerHTML = outerHtml.slice(0, openingTagNameEnd)
      + ' ?hidden="${/[\\\\/]Default$/.test(this.profileState.profilePath)}"'
      + outerHtml.slice(openingTagNameEnd)
  },
  (template) => template.text.includes('onRemoveButtonClick_'),
)
