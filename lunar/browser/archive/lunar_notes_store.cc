// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/archive/lunar_notes_store.h"

#include <string_view>
#include <utility>

#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/json/string_escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"

namespace lunar {

namespace {

constexpr base::FilePath::CharType kPagesDir[] = FILE_PATH_LITERAL("Pages");
constexpr std::string_view kFragment = "#:~:text=";
constexpr size_t kMaxNoteBytes = 4 * 1024 * 1024;
constexpr size_t kMaxQuoteBytes = 8 * 1024;
constexpr size_t kMaxNameBytes = 80;
constexpr size_t kMaxEntries = 10000;
constexpr size_t kMaxResults = 200;
constexpr size_t kMaxResultLine = 240;
constexpr base::FilePath::CharType kTrashDir[] = FILE_PATH_LITERAL(".trash");
constexpr base::FilePath::CharType kNoteExtension[] = FILE_PATH_LITERAL(".md");
// How long a failed lookup trusts the last scan before scanning again.
constexpr base::TimeDelta kRescanAfter = base::Seconds(10);

std::string Today() {
  base::Time::Exploded now;
  base::Time::Now().LocalExplode(&now);
  return base::StringPrintf("%04d-%02d-%02d", now.year, now.month,
                            now.day_of_month);
}

std::string PageKey(const GURL& page) {
  return page.GetWithoutRef().spec();
}

// The `url:` line of a note's front matter.
std::string FrontMatterUrl(std::string_view note) {
  if (!note.starts_with("---\n")) {
    return {};
  }
  const size_t end = note.find("\n---", 3);
  if (end == std::string_view::npos) {
    return {};
  }
  for (std::string_view line : base::SplitStringPiece(
           note.substr(4, end - 4), "\n", base::TRIM_WHITESPACE,
           base::SPLIT_WANT_NONEMPTY)) {
    if (line.starts_with("url:")) {
      return std::string(
          base::TrimWhitespaceASCII(line.substr(4), base::TRIM_ALL));
    }
  }
  return {};
}

// A file name from a page title: no characters that trouble file systems or
// Markdown links, kept short.
std::string SafeName(const std::string& title) {
  std::string name;
  for (char c : title) {
    if (static_cast<unsigned char>(c) < 0x20 ||
        std::string_view("/\\:*?\"<>|#^[]").find(c) !=
            std::string_view::npos) {
      c = ' ';
    }
    if (c == ' ' && (name.empty() || name.back() == ' ')) {
      continue;
    }
    name += c;
  }
  name = std::string(base::TruncateUTF8ToByteSize(name, kMaxNameBytes));
  name = std::string(base::TrimWhitespaceASCII(name, base::TRIM_ALL));
  while (!name.empty() && name.front() == '.') {
    name.erase(0, 1);
  }
  return name;
}

// The quote as Markdown blockquote lines, blank runs squeezed to one.
std::string QuoteLines(const std::string& quote) {
  std::string out;
  bool blank = false;
  for (std::string_view line : base::SplitStringPiece(
           base::TruncateUTF8ToByteSize(quote, kMaxQuoteBytes), "\n",
           base::TRIM_WHITESPACE, base::SPLIT_WANT_ALL)) {
    if (line.empty()) {
      blank = !out.empty();
      continue;
    }
    if (blank) {
      out += ">\n";
      blank = false;
    }
    base::StrAppend(&out, {"> ", line, "\n"});
  }
  return out;
}

base::Value Error(std::string_view message) {
  return base::Value(base::DictValue().Set("error", message));
}

bool IsNote(const base::FilePath& path) {
  return path.MatchesExtension(kNoteExtension);
}

double Millis(base::Time time) {
  return time.InMillisecondsFSinceUnixEpochIgnoringNull();
}

}  // namespace

std::string LinkTarget(const GURL& url) {
  std::string target;
  for (char c : url.spec()) {
    if (c == '(') {
      target += "%28";
    } else if (c == ')') {
      target += "%29";
    } else {
      target += c;
    }
  }
  return target;
}

NotesStore::NotesStore(base::FilePath root) : root_(std::move(root)) {}

NotesStore::~NotesStore() = default;

base::FilePath NotesStore::PagesDir() const {
  return root_.Append(kPagesDir);
}

void NotesStore::Scan() {
  pages_.clear();
  scanned_ = base::TimeTicks::Now();
  // Page notes start in Pages/ but can be moved anywhere in the notes folder.
  base::FileEnumerator notes(root_, /*recursive=*/true,
                             base::FileEnumerator::FILES,
                             FILE_PATH_LITERAL("*.md"));
  for (base::FilePath note = notes.Next(); !note.empty();
       note = notes.Next()) {
    // Skips .trash, .obsidian and the like.
    if (Resolve(Relative(note)).empty()) {
      continue;
    }
    std::string head;
    // The front matter is at the top: no need for the whole note.
    base::ReadFileToStringWithMaxSize(note, &head, 4096);
    std::string url = FrontMatterUrl(head);
    if (!url.empty()) {
      pages_.emplace(std::move(url), note);
    }
  }
}

base::FilePath NotesStore::Find(const std::string& url) {
  auto it = pages_.find(url);
  if (it != pages_.end() && base::PathExists(it->second)) {
    return it->second;
  }
  // Notes can be added, renamed or removed from outside Lunar.
  if (scanned_.is_null() ||
      base::TimeTicks::Now() - scanned_ > kRescanAfter ||
      it != pages_.end()) {
    Scan();
    it = pages_.find(url);
    if (it != pages_.end()) {
      return it->second;
    }
  }
  return {};
}

base::FilePath NotesStore::NewNotePath(const std::string& title,
                                       const GURL& page) const {
  std::string name = SafeName(title);
  if (name.empty()) {
    name = SafeName(std::string(page.host()));
  }
  if (name.empty()) {
    name = "Untitled";
  }
  base::FilePath path =
      PagesDir().Append(base::FilePath::FromUTF8Unsafe(name + ".md"));
  for (int i = 2; base::PathExists(path) && i < 1000; ++i) {
    path = PagesDir().Append(base::FilePath::FromUTF8Unsafe(
        base::StringPrintf("%s (%d).md", name.c_str(), i)));
  }
  return path;
}

std::vector<std::string> NotesStore::Highlights(const GURL& page) {
  std::vector<std::string> directives;
  const base::FilePath note = Find(PageKey(page));
  std::string text;
  if (note.empty() ||
      !base::ReadFileToStringWithMaxSize(note, &text, kMaxNoteBytes)) {
    return directives;
  }
  // Links back to this page, as `(<page>#:~:text=<directive>)`.
  const std::string target = LinkTarget(page.GetWithoutRef());
  for (size_t at = text.find(kFragment); at != std::string::npos;
       at = text.find(kFragment, at + 1)) {
    const size_t open = text.rfind('(', at);
    if (open == std::string::npos ||
        std::string_view(text).substr(open + 1, at - open - 1) != target) {
      continue;
    }
    const size_t begin = at + kFragment.size();
    const size_t end = text.find_first_of(") \t\n", begin);
    if (end != std::string::npos && end > begin && text[end] == ')') {
      directives.push_back(text.substr(begin, end - begin));
    }
  }
  return directives;
}

bool NotesStore::AddHighlight(const GURL& page,
                              const std::string& title,
                              const std::string& quote,
                              const std::string& directive) {
  const std::string lines = QuoteLines(quote);
  if (lines.empty() || directive.empty() ||
      directive.find_first_of(") \t\n") != std::string::npos) {
    return false;
  }
  const GURL address = page.GetWithoutRef();
  const std::string key = address.spec();
  base::FilePath note = Find(key);
  std::string text;
  if (note.empty()) {
    if (!base::CreateDirectory(PagesDir())) {
      return false;
    }
    note = NewNotePath(title, page);
    const std::string heading =
        title.empty() ? std::string(page.host()) : title;
    text = base::StrCat({"---\nurl: ", key,
                         "\ntitle: ", base::GetQuotedJSONString(heading),
                         "\ncreated: ", Today(), "\n---\n\n# ", heading,
                         "\n\n[", address.host(), "](", LinkTarget(address),
                         ")\n"});
  } else if (!base::ReadFileToStringWithMaxSize(note, &text, kMaxNoteBytes)) {
    return false;
  }
  if (!text.empty() && text.back() != '\n') {
    text += '\n';
  }
  base::StrAppend(&text, {"\n", lines, "> — [↗ jump to text](",
                          LinkTarget(address), kFragment, directive, ") · ",
                          Today(), "\n"});
  if (!base::ImportantFileWriter::WriteFileAtomically(note, text)) {
    return false;
  }
  pages_[key] = note;
  return true;
}

std::set<std::string> NotesStore::NotedPages() {
  Scan();
  std::set<std::string> pages;
  for (const auto& [url, note] : pages_) {
    pages.insert(url);
  }
  return pages;
}

base::FilePath NotesStore::Resolve(const std::string& relative) const {
  if (relative.empty() || relative.size() > 1024) {
    return {};
  }
  const base::FilePath path = base::FilePath::FromUTF8Unsafe(relative);
  if (path.IsAbsolute() || path.ReferencesParent()) {
    return {};
  }
  for (const auto& part : path.GetComponents()) {
    if (part.empty() || part[0] == '.') {
      return {};
    }
  }
  return root_.Append(path);
}

std::string NotesStore::Relative(const base::FilePath& path) const {
  base::FilePath relative;
  if (!root_.AppendRelativePath(path, &relative)) {
    return {};
  }
  return relative.AsUTF8Unsafe();
}

base::Value NotesStore::List() {
  base::CreateDirectory(root_);
  base::ListValue entries;
  base::FileEnumerator files(
      root_, /*recursive=*/true,
      base::FileEnumerator::FILES | base::FileEnumerator::DIRECTORIES);
  for (base::FilePath path = files.Next();
       !path.empty() && entries.size() < kMaxEntries; path = files.Next()) {
    const std::string relative = Relative(path);
    const bool dir = files.GetInfo().IsDirectory();
    // Skips .trash, .obsidian and the like, and files that aren't notes.
    if (Resolve(relative).empty() || (!dir && !IsNote(path))) {
      continue;
    }
    entries.Append(base::DictValue()
                       .Set("path", relative)
                       .Set("dir", dir)
                       .Set("modified",
                            Millis(files.GetInfo().GetLastModifiedTime())));
  }
  return base::Value(base::DictValue()
                         .Set("root", root_.AsUTF8Unsafe())
                         .Set("entries", std::move(entries)));
}

base::Value NotesStore::Read(const std::string& relative) {
  const base::FilePath path = Resolve(relative);
  std::string text;
  base::File::Info info;
  if (path.empty() || !IsNote(path) || !base::GetFileInfo(path, &info) ||
      !base::ReadFileToStringWithMaxSize(path, &text, kMaxNoteBytes)) {
    return Error("Can't open this note.");
  }
  return base::Value(base::DictValue()
                         .Set("text", std::move(text))
                         .Set("modified", Millis(info.last_modified)));
}

base::Value NotesStore::Write(const std::string& relative,
                              const std::string& text) {
  const base::FilePath path = Resolve(relative);
  if (path.empty() || !IsNote(path) || text.size() > kMaxNoteBytes) {
    return Error("Can't save this note.");
  }
  base::File::Info info;
  if (!base::CreateDirectory(path.DirName()) ||
      !base::ImportantFileWriter::WriteFileAtomically(path, text) ||
      !base::GetFileInfo(path, &info)) {
    return Error("Couldn't save the note.");
  }
  return base::Value(
      base::DictValue().Set("modified", Millis(info.last_modified)));
}

base::Value NotesStore::Create(const std::string& folder,
                               const std::string& name) {
  const base::FilePath dir = folder.empty() ? root_ : Resolve(folder);
  std::string safe = SafeName(name);
  if (safe.empty()) {
    safe = "Untitled";
  }
  if (dir.empty() || !base::CreateDirectory(dir)) {
    return Error("Can't make a note there.");
  }
  base::FilePath path = dir.Append(base::FilePath::FromUTF8Unsafe(safe + ".md"));
  for (int i = 2; base::PathExists(path) && i < 1000; ++i) {
    path = dir.Append(base::FilePath::FromUTF8Unsafe(
        base::StringPrintf("%s %d.md", safe.c_str(), i)));
  }
  if (!base::ImportantFileWriter::WriteFileAtomically(
          path, base::StrCat({"# ", safe, "\n\n"}))) {
    return Error("Couldn't make the note.");
  }
  return base::Value(base::DictValue().Set("path", Relative(path)));
}

base::Value NotesStore::CreateFolder(const std::string& relative) {
  const base::FilePath path = Resolve(relative);
  if (path.empty() || !base::CreateDirectory(path)) {
    return Error("Couldn't make the folder.");
  }
  return base::Value(base::DictValue().Set("path", Relative(path)));
}

base::Value NotesStore::Move(const std::string& from, const std::string& to) {
  const base::FilePath source = Resolve(from);
  const base::FilePath target = Resolve(to);
  if (source.empty() || target.empty() || !base::PathExists(source) ||
      source.IsParent(target)) {
    return Error("Can't move that there.");
  }
  if (!base::DirectoryExists(source) && !IsNote(target)) {
    return Error("Note names end in .md.");
  }
  if (base::PathExists(target)) {
    return Error("Something with that name is already there.");
  }
  if (!base::CreateDirectory(target.DirName()) ||
      !base::Move(source, target)) {
    return Error("Couldn't move it.");
  }
  pages_.clear();
  scanned_ = base::TimeTicks();
  return base::Value(base::DictValue().Set("path", Relative(target)));
}

base::Value NotesStore::Trash(const std::string& relative) {
  const base::FilePath source = Resolve(relative);
  const base::FilePath trash = root_.Append(kTrashDir);
  if (source.empty() || !base::PathExists(source) ||
      !base::CreateDirectory(trash)) {
    return Error("Can't delete that.");
  }
  base::Time::Exploded now;
  base::Time::Now().LocalExplode(&now);
  const base::FilePath target = trash.Append(base::FilePath::FromUTF8Unsafe(
      base::StringPrintf("%04d%02d%02d-%02d%02d%02d %s", now.year, now.month,
                         now.day_of_month, now.hour, now.minute, now.second,
                         source.BaseName().AsUTF8Unsafe().c_str())));
  if (!base::Move(source, target)) {
    return Error("Couldn't delete it.");
  }
  pages_.clear();
  scanned_ = base::TimeTicks();
  return base::Value(base::DictValue());
}

base::Value NotesStore::Search(const std::string& query) {
  const std::string needle = base::ToLowerASCII(
      base::TrimWhitespaceASCII(query, base::TRIM_ALL));
  base::ListValue results;
  if (needle.size() < 2) {
    return base::Value(std::move(results));
  }
  base::FileEnumerator files(root_, /*recursive=*/true,
                             base::FileEnumerator::FILES,
                             FILE_PATH_LITERAL("*.md"));
  for (base::FilePath path = files.Next();
       !path.empty() && results.size() < kMaxResults; path = files.Next()) {
    const std::string relative = Relative(path);
    std::string text;
    if (Resolve(relative).empty() ||
        !base::ReadFileToStringWithMaxSize(path, &text, kMaxNoteBytes)) {
      continue;
    }
    const bool name_matches =
        base::ToLowerASCII(path.BaseName().AsUTF8Unsafe()).find(needle) !=
        std::string::npos;
    if (name_matches) {
      results.Append(base::DictValue()
                         .Set("path", relative)
                         .Set("line", 0)
                         .Set("text", ""));
    }
    int number = 0;
    for (std::string_view line : base::SplitStringPiece(
             text, "\n", base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL)) {
      ++number;
      if (results.size() >= kMaxResults) {
        break;
      }
      if (base::ToLowerASCII(line).find(needle) == std::string::npos) {
        continue;
      }
      results.Append(base::DictValue()
                         .Set("path", relative)
                         .Set("line", number)
                         .Set("text", std::string(base::TruncateUTF8ToByteSize(
                                          base::TrimWhitespaceASCII(
                                              line, base::TRIM_ALL),
                                          kMaxResultLine))));
    }
  }
  return base::Value(std::move(results));
}

base::Value NotesStore::Call(const std::string& method,
                             const base::ListValue& args) {
  auto arg = [&args](size_t i) -> std::string {
    return i < args.size() && args[i].is_string() ? args[i].GetString()
                                                  : std::string();
  };
  if (method == "list") {
    return List();
  }
  if (method == "read") {
    return Read(arg(0));
  }
  if (method == "write") {
    return Write(arg(0), arg(1));
  }
  if (method == "create") {
    return Create(arg(0), arg(1));
  }
  if (method == "createFolder") {
    return CreateFolder(arg(0));
  }
  if (method == "move") {
    return Move(arg(0), arg(1));
  }
  if (method == "trash") {
    return Trash(arg(0));
  }
  if (method == "search") {
    return Search(arg(0));
  }
  if (method == "pageNote") {
    const base::FilePath note = Find(GURL(arg(0)).GetWithoutRef().spec());
    return base::Value(base::DictValue().Set(
        "path", note.empty() ? std::string() : Relative(note)));
  }
  return Error("Unknown request.");
}

}  // namespace lunar
