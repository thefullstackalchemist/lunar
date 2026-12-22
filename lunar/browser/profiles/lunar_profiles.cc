// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/profiles/lunar_profiles.h"

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/common/chrome_constants.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace lunar {

namespace {

constexpr char16_t kGeneralDisplayName[] = u"General";
constexpr size_t kMinLength = 3;
constexpr size_t kMaxLength = 32;

std::string DirName(const base::FilePath& profile_dir) {
  return profile_dir.BaseName().AsUTF8Unsafe();
}

bool IsNameChar(char c) {
  return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
         c == '_';
}

// "Client ACME!" -> "client-acme", padded or cut to fit the rules.
std::string Slugify(const std::u16string& display_name) {
  std::string slug;
  for (char c : base::UTF16ToUTF8(display_name)) {
    if (c >= 'A' && c <= 'Z') {
      c = c - 'A' + 'a';
    }
    if (IsNameChar(c)) {
      slug += c;
    } else if (!slug.empty() && slug.back() != '-') {
      slug += '-';
    }
  }
  while (!slug.empty() && (slug.back() == '-' || slug.back() == '_')) {
    slug.pop_back();
  }
  if (slug.size() > kMaxLength - 3) {
    slug.resize(kMaxLength - 3);
  }
  if (slug.size() < kMinLength) {
    slug = "profile";
  }
  return slug;
}

void SetUpProfileAt(const base::FilePath& profile_dir) {
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  PrefService* local_state = g_browser_process->local_state();
  if (!profile_manager || !local_state) {
    return;
  }
  ProfileAttributesEntry* entry =
      profile_manager->GetProfileAttributesStorage()
          .GetProfileAttributesWithPath(profile_dir);
  if (!entry) {
    return;
  }

  const bool general = IsGeneralProfile(profile_dir);
  if (general && entry->IsUsingDefaultName()) {
    entry->SetLocalProfileName(kGeneralDisplayName, /*is_default_name=*/false);
  }
  if (GetGivenName(*local_state, profile_dir)) {
    return;
  }
  if (general) {
    SetGivenName(*local_state, profile_dir, kGeneralGivenName);
    return;
  }
  const std::string stem = Slugify(entry->GetLocalProfileName());
  std::string name = stem;
  for (int i = 2; IsGivenNameTaken(*local_state, name); ++i) {
    name = stem + "-" + base::NumberToString(i);
  }
  SetGivenName(*local_state, profile_dir, name);
}

}  // namespace

void RegisterLocalStatePrefs(PrefRegistrySimple* registry) {
  registry->RegisterDictionaryPref(kGivenNamesPref);
}

bool IsGeneralProfile(const base::FilePath& profile_dir) {
  return profile_dir.BaseName().value() == chrome::kInitialProfile;
}

bool IsValidGivenName(std::string_view name) {
  if (name.size() < kMinLength || name.size() > kMaxLength ||
      name.front() == '-' || name.front() == '_') {
    return false;
  }
  for (char c : name) {
    if (!IsNameChar(c)) {
      return false;
    }
  }
  return true;
}

std::optional<std::string> GetGivenName(PrefService& local_state,
                                        const base::FilePath& profile_dir) {
  const std::string* name =
      local_state.GetDict(kGivenNamesPref).FindString(DirName(profile_dir));
  return name ? std::optional<std::string>(*name) : std::nullopt;
}

bool IsGivenNameTaken(PrefService& local_state, std::string_view name) {
  // Names of deleted profiles stay taken, so a name always means one profile.
  for (const auto [dir, value] : local_state.GetDict(kGivenNamesPref)) {
    if (value.is_string() && value.GetString() == name) {
      return true;
    }
  }
  return false;
}

bool SetGivenName(PrefService& local_state,
                  const base::FilePath& profile_dir,
                  std::string_view name) {
  if (GetGivenName(local_state, profile_dir) || !IsValidGivenName(name) ||
      IsGivenNameTaken(local_state, name)) {
    return false;
  }
  ScopedDictPrefUpdate(&local_state, kGivenNamesPref)
      ->Set(DirName(profile_dir), name);
  return true;
}

void SetUpProfile(Profile* profile) {
  if (!profile || !profile->IsRegularProfile()) {
    return;
  }
  // A new profile joins ProfileAttributesStorage just after this runs.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&SetUpProfileAt, profile->GetPath()));
}

}  // namespace lunar
