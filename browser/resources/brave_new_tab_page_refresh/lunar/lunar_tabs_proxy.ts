/* Copyright (c) 2026 The Lunar Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import * as mojom from 'gen/brave/lunar/browser/tabs/lunar_tabs.mojom.m.js'

export type OpenTab = mojom.OpenTab

let instance: LunarTabsProxy | null = null

export class LunarTabsProxy {
  handler = mojom.TabsHandler.getRemote()
  callbackRouter = new mojom.TabsPageCallbackRouter()

  constructor() {
    this.handler.setPage(this.callbackRouter.$.bindNewPipeAndPassRemote())
  }

  static getInstance() {
    if (!instance) {
      instance = new LunarTabsProxy()
    }
    return instance
  }
}
