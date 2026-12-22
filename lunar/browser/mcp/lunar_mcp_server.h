// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_MCP_LUNAR_MCP_SERVER_H_
#define BRAVE_LUNAR_BROWSER_MCP_LUNAR_MCP_SERVER_H_

#include <string>

#include "base/feature_list.h"
#include "base/functional/callback.h"
#include "base/values.h"

class PrefRegistrySimple;
class Profile;

namespace user_prefs {
class PrefRegistrySyncable;
}  // namespace user_prefs

// Lunar's MCP server: lets MCP clients (Claude Code, Lunar's agent) read the
// user's tabs and folders, over http://127.0.0.1:47137/mcp. Each profile has
// its own token, in "<profile dir>/Lunar MCP Token", sent as
// "Authorization: Bearer <token>"; a request only sees that profile.
//
// What leaves the browser is limited on purpose: tab titles, URLs, folders,
// and the <head> metadata that says what a page is (description, Open Graph,
// canonical URL). Never page bodies. Sites in the profile's
// lunar.ai.blocked_sites list don't appear at all. Every call is logged to
// "<profile dir>/Lunar MCP Audit.log".
namespace lunar {

// Off by default: --enable-features=LunarMcpServer. Rover doesn't need it: it
// calls the tools in-process.
BASE_DECLARE_FEATURE(kLunarMcpServer);

inline constexpr char kBlockedSitesPref[] = "lunar.ai.blocked_sites";
// Whether this profile's data may go to a cloud AI model. Off: Rover uses
// only the local model.
inline constexpr char kAllowCloudAIPref[] = "lunar.ai.allow_cloud";

void RegisterMcpProfilePrefs(user_prefs::PrefRegistrySyncable* registry);

// The tools, as MCP tool definitions (name, description, inputSchema).
base::ListValue BrowserToolDefinitions();

// Runs a tool for `profile`, with the same limits and audit log as MCP calls.
// `result` is JSON-like data, or a message when `error` is true.
using BrowserToolCallback =
    base::OnceCallback<void(base::Value result, bool error)>;
void CallBrowserTool(Profile* profile,
                     const std::string& caller,
                     const std::string& name,
                     const base::DictValue& arguments,
                     BrowserToolCallback callback);

// Browser process lifetime: after the main message loop starts, and at
// teardown.
void StartMcpServer();
void StopMcpServer();

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_MCP_LUNAR_MCP_SERVER_H_
