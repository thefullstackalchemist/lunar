// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/archive/lunar_notes_service.h"

#include <utility>

#include "base/task/thread_pool.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"

namespace lunar {

namespace {
constexpr base::FilePath::CharType kNotesDir[] =
    FILE_PATH_LITERAL("Lunar Notes");
}  // namespace

void RegisterNotesProfilePrefs(PrefRegistrySimple* registry) {
  registry->RegisterFilePathPref(kNotesFolderPref, base::FilePath());
}

NotesService::NotesService(const base::FilePath& profile_path,
                           PrefService* prefs)
    : default_folder_(profile_path.Append(kNotesDir)),
      prefs_(prefs),
      task_runner_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
           base::TaskShutdownBehavior::BLOCK_SHUTDOWN})) {
  Open();
}

NotesService::~NotesService() = default;

void NotesService::Open() {
  const base::FilePath chosen = prefs_->GetFilePath(kNotesFolderPref);
  folder_ = chosen.IsAbsolute() ? chosen : default_folder_;
  // The old store finishes its queued work first: same sequence.
  store_ = base::SequenceBound<NotesStore>(task_runner_, folder_);
}

void NotesService::SetFolder(const base::FilePath& folder) {
  prefs_->SetFilePath(kNotesFolderPref, folder);
  Open();
}

void NotesService::Highlights(
    const GURL& page,
    base::OnceCallback<void(std::vector<std::string>)> done) {
  store_.AsyncCall(&NotesStore::Highlights)
      .WithArgs(page)
      .Then(std::move(done));
}

void NotesService::AddHighlight(const GURL& page,
                                const std::string& title,
                                const std::string& quote,
                                const std::string& directive,
                                base::OnceCallback<void(bool)> done) {
  store_.AsyncCall(&NotesStore::AddHighlight)
      .WithArgs(page, title, quote, directive)
      .Then(std::move(done));
}

void NotesService::NotedPages(
    base::OnceCallback<void(std::set<std::string>)> done) {
  store_.AsyncCall(&NotesStore::NotedPages).Then(std::move(done));
}

void NotesService::Call(const std::string& method,
                        base::ListValue args,
                        base::OnceCallback<void(base::Value)> done) {
  store_.AsyncCall(&NotesStore::Call)
      .WithArgs(method, std::move(args))
      .Then(std::move(done));
}

}  // namespace lunar
