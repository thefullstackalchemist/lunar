// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_PROFILES_LUNAR_PROFILES_H_
#define BRAVE_LUNAR_BROWSER_PROFILES_LUNAR_PROFILES_H_

#include <optional>
#include <string>
#include <string_view>

class PrefRegistrySimple;
class PrefService;
class Profile;

namespace base {
class FilePath;
}  // namespace base

// Lunar profiles. The first profile is "General" and can't be deleted. Every
// profile has a display name, which the user can change, and a given name: a
// unique id like "work" that is set once and never changes.
namespace lunar {

// Local state: profile directory name -> given name.
inline constexpr char kGivenNamesPref[] = "lunar.profiles.given_names";
inline constexpr char kGeneralGivenName[] = "general";

void RegisterLocalStatePrefs(PrefRegistrySimple* registry);

// True for the General profile, which can't be deleted.
bool IsGeneralProfile(const base::FilePath& profile_dir);

// 3 to 32 of a-z, 0-9, '-' and '_', starting with a letter or digit.
bool IsValidGivenName(std::string_view name);

std::optional<std::string> GetGivenName(PrefService& local_state,
                                        const base::FilePath& profile_dir);
bool IsGivenNameTaken(PrefService& local_state, std::string_view name);

// Sets the profile's given name, only if it has none yet and `name` is valid
// and free. Returns whether it was set.
bool SetGivenName(PrefService& local_state,
                  const base::FilePath& profile_dir,
                  std::string_view name);

// Names a new profile: General gets its display name, and every profile
// without a given name gets one made from its display name.
void SetUpProfile(Profile* profile);

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_PROFILES_LUNAR_PROFILES_H_
