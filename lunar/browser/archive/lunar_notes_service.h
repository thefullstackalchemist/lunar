// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_NOTES_SERVICE_H_
#define BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_NOTES_SERVICE_H_

#include <set>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/threading/sequence_bound.h"
#include "base/values.h"
#include "brave/lunar/browser/archive/lunar_notes_store.h"
#include "components/keyed_service/core/keyed_service.h"
#include "url/gurl.h"

class PrefRegistrySimple;
class PrefService;

namespace lunar {

// The notes folder the user picked; empty for <profile>/Lunar Notes.
inline constexpr char kNotesFolderPref[] = "lunar.notes.folder";

void RegisterNotesProfilePrefs(PrefRegistrySimple* registry);

// A profile's notes (see NotesStore). Regular profiles only.
class NotesService : public KeyedService {
 public:
  NotesService(const base::FilePath& profile_path, PrefService* prefs);
  NotesService(const NotesService&) = delete;
  NotesService& operator=(const NotesService&) = delete;
  ~NotesService() override;

  void Highlights(const GURL& page,
                  base::OnceCallback<void(std::vector<std::string>)> done);
  void AddHighlight(const GURL& page,
                    const std::string& title,
                    const std::string& quote,
                    const std::string& directive,
                    base::OnceCallback<void(bool)> done);
  void NotedPages(base::OnceCallback<void(std::set<std::string>)> done);
  // See NotesStore::Call.
  void Call(const std::string& method,
            base::ListValue args,
            base::OnceCallback<void(base::Value)> done);

  const base::FilePath& folder() const { return folder_; }
  // Uses `folder` for notes from now on; empty for the default.
  void SetFolder(const base::FilePath& folder);

 private:
  void Open();

  const base::FilePath default_folder_;
  const raw_ptr<PrefService> prefs_;
  const scoped_refptr<base::SequencedTaskRunner> task_runner_;
  base::FilePath folder_;
  base::SequenceBound<NotesStore> store_;
};

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_NOTES_SERVICE_H_
