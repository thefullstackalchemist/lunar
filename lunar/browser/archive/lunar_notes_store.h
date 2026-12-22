// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_NOTES_STORE_H_
#define BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_NOTES_STORE_H_

#include <map>
#include <set>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/time/time.h"
#include "base/values.h"
#include "url/gurl.h"

namespace lunar {

// Lunar's notes: plain Markdown files under <profile>/Lunar Notes, readable by
// any editor. Each page with highlights has its own note in Pages/, found by
// the `url:` line of its front matter. Every highlight is a quote followed by
// a text-fragment link (`#:~:text=`) that jumps back to it, and the note is
// the only record of it: delete the quote and the highlight goes too.
//
// Lives on a background sequence: every method touches the disk.
class NotesStore {
 public:
  explicit NotesStore(base::FilePath root);
  NotesStore(const NotesStore&) = delete;
  NotesStore& operator=(const NotesStore&) = delete;
  ~NotesStore();

  // The text-fragment directives (what follows `#:~:text=`) of `page`'s
  // highlights, in note order.
  std::vector<std::string> Highlights(const GURL& page);

  // Adds a highlight to `page`'s note, making the note if needed.
  bool AddHighlight(const GURL& page,
                    const std::string& title,
                    const std::string& quote,
                    const std::string& directive);

  // Addresses (no #fragment) of pages that have a note.
  std::set<std::string> NotedPages();

  // chrome://notes's requests. `method` is one of list, read, write, create,
  // createFolder, move, trash, search, pageNote; paths are relative to the notes folder
  // and can't leave it. Returns the reply, or a dict with "error".
  base::Value Call(const std::string& method, const base::ListValue& args);

 private:
  // `relative` under the notes folder, or empty if it's unsafe: absolute,
  // with "..", or inside a hidden folder such as .trash or .obsidian.
  base::FilePath Resolve(const std::string& relative) const;
  std::string Relative(const base::FilePath& path) const;
  base::Value List();
  base::Value Read(const std::string& relative);
  base::Value Write(const std::string& relative, const std::string& text);
  base::Value Create(const std::string& folder, const std::string& name);
  base::Value CreateFolder(const std::string& relative);
  base::Value Move(const std::string& from, const std::string& to);
  base::Value Trash(const std::string& relative);
  base::Value Search(const std::string& query);

  base::FilePath PagesDir() const;
  // `page`'s note, or an empty path.
  base::FilePath Find(const std::string& url);
  // Re-reads which note belongs to which page.
  void Scan();
  base::FilePath NewNotePath(const std::string& title,
                             const GURL& page) const;

  const base::FilePath root_;
  // Page address (no #fragment) -> its note.
  std::map<std::string, base::FilePath> pages_;
  base::TimeTicks scanned_;
};

// `url` with ( and ) escaped, as a Markdown link target.
std::string LinkTarget(const GURL& url);

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_NOTES_STORE_H_
