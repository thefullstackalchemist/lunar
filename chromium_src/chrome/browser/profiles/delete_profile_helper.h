/* Copyright (c) 2026 The Lunar Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_CHROMIUM_SRC_CHROME_BROWSER_PROFILES_DELETE_PROFILE_HELPER_H_
#define BRAVE_CHROMIUM_SRC_CHROME_BROWSER_PROFILES_DELETE_PROFILE_HELPER_H_

// Lunar: wrap profile deletion so the General profile is never deleted.
#define MaybeScheduleProfileForDeletion(...)                \
  MaybeScheduleProfileForDeletion_ChromiumImpl(__VA_ARGS__); \
  void MaybeScheduleProfileForDeletion(__VA_ARGS__)

#include <chrome/browser/profiles/delete_profile_helper.h>  // IWYU pragma: export

#undef MaybeScheduleProfileForDeletion

#endif  // BRAVE_CHROMIUM_SRC_CHROME_BROWSER_PROFILES_DELETE_PROFILE_HELPER_H_
