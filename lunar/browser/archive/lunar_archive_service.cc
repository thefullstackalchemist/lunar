// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/archive/lunar_archive_service.h"

#include <utility>
#include <vector>

#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "components/bookmarks/browser/bookmark_node.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/mhtml_generation_params.h"
#include "crypto/sha2.h"

namespace lunar {

namespace {

constexpr base::FilePath::CharType kArchiveDir[] =
    FILE_PATH_LITERAL("Lunar Archive");
constexpr char kTextExtension[] = ".json";
constexpr char kPageExtension[] = ".mhtml";

// Reads the page's main text, roughly as reader mode would: the article (or
// main part, or body) without navigation, ads, scripts and forms. Runs in an
// isolated world and changes nothing on the page.
constexpr char16_t kReadingCopyScript[] = uR"((() => {
  const pick = document.querySelector('article') ||
      document.querySelector('main, [role="main"]') || document.body;
  if (!pick) {
    return null;
  }
  const root = pick.cloneNode(true);
  // An article's own header holds its title: drop headers and footers only
  // when reading the whole page.
  const chrome = pick === document.body ? 'header, footer, ' : '';
  root.querySelectorAll(chrome + 'script, style, noscript, template, nav, ' +
      'aside, form, iframe, svg, canvas, button, [hidden], ' +
      '[aria-hidden="true"]').forEach((e) => e.remove());
  root.querySelectorAll('h1, h2, h3').forEach((e) => e.prepend('# '));
  root.querySelectorAll('li').forEach((e) => e.prepend('- '));
  root.querySelectorAll('p, h1, h2, h3, h4, h5, h6, li, pre, blockquote, ' +
      'tr, br, div, section').forEach((e) => e.append('\n'));
  const text = root.textContent.split('\n')
      .map((line) => line.replace(/\s+/g, ' ').trim())
      .filter(Boolean).join('\n');
  const meta = (selector) =>
      document.head?.querySelector(selector)?.getAttribute('content') || '';
  return {
    title: document.title,
    description: meta('meta[name="description"]') ||
        meta('meta[property="og:description"]'),
    lang: document.documentElement.lang || '',
    text: text.slice(0, 500000),
  };
})())";

// Pages are saved under a hash of their URL (without the #fragment).
std::string KeyFor(const GURL& url) {
  return base::ToLowerASCII(
             base::HexEncode(crypto::SHA256HashString(
                 url.GetWithoutRef().spec())))
      .substr(0, 32);
}

bool CanSave(const GURL& url) {
  return url.SchemeIsHTTPOrHTTPS();
}

std::set<std::string> ListKeys(const base::FilePath& dir,
                               const base::FilePath::StringType& pattern) {
  std::set<std::string> keys;
  base::FileEnumerator files(dir, /*recursive=*/false,
                             base::FileEnumerator::FILES, pattern);
  for (base::FilePath file = files.Next(); !file.empty();
       file = files.Next()) {
    keys.insert(file.BaseName().RemoveExtension().AsUTF8Unsafe());
  }
  return keys;
}

bool WriteText(const base::FilePath& file, const std::string& json) {
  if (!base::WriteFile(file, json)) {
    return false;
  }
#if BUILDFLAG(IS_POSIX)
  base::SetPosixFilePermissions(file, 0600);
#endif
  return true;
}

void DeleteFiles(const base::FilePath& dir, std::vector<std::string> keys) {
  for (const std::string& key : keys) {
    base::DeleteFile(dir.AppendASCII(key + kTextExtension));
    base::DeleteFile(dir.AppendASCII(key + kPageExtension));
  }
}

}  // namespace

ArchiveService::Listing::Listing() = default;
ArchiveService::Listing::Listing(Listing&&) = default;
ArchiveService::Listing::~Listing() = default;

ArchiveService::ArchiveService(Profile* profile,
                               bookmarks::BookmarkModel* bookmarks)
    : profile_(profile),
      bookmarks_(bookmarks),
      dir_(profile->GetPath().Append(kArchiveDir)),
      file_task_runner_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
           base::TaskShutdownBehavior::BLOCK_SHUTDOWN})) {
  observation_.Observe(bookmarks_);
  // Makes the folder and lists what's saved.
  file_task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(
          [](base::FilePath dir) {
            Listing listing;
            if (base::CreateDirectory(dir)) {
#if BUILDFLAG(IS_POSIX)
              base::SetPosixFilePermissions(dir, 0700);
#endif
              listing.texts = ListKeys(dir, FILE_PATH_LITERAL("*.json"));
              listing.pages = ListKeys(dir, FILE_PATH_LITERAL("*.mhtml"));
            }
            return listing;
          },
          dir_),
      base::BindOnce(&ArchiveService::OnListed, weak_factory_.GetWeakPtr()));
}

ArchiveService::~ArchiveService() = default;

void ArchiveService::OnListed(Listing listing) {
  saved_.merge(listing.texts);
  // A full page without its reading copy is an unfinished save.
  for (const std::string& key : listing.pages) {
    if (saved_.contains(key)) {
      pages_.insert(key);
    }
  }
  listed_ = true;
}

bool ArchiveService::HasCopy(const GURL& url) const {
  return CanSave(url) && pages_.contains(KeyFor(url));
}

base::FilePath ArchiveService::CopyPath(const GURL& url) const {
  return dir_.AppendASCII(KeyFor(url) + kPageExtension);
}

void ArchiveService::MaybeSave(content::WebContents* contents) {
  const GURL url = contents->GetLastCommittedURL();
  if (!listed_ || !CanSave(url) || contents->IsLoading() ||
      !(bookmarks_->IsBookmarked(url) ||
        bookmarks_->IsBookmarked(url.GetWithoutRef()))) {
    return;
  }
  const std::string key = KeyFor(url);
  if (saved_.contains(key) || saving_.contains(key)) {
    return;
  }
  // Not error pages.
  content::NavigationEntry* entry =
      contents->GetController().GetLastCommittedEntry();
  const int status = entry ? entry->GetHttpStatusCode() : 0;
  content::RenderFrameHost* frame = contents->GetPrimaryMainFrame();
  if (status < 200 || status >= 300 || !frame ||
      !frame->IsRenderFrameLive()) {
    return;
  }
  saving_.insert(key);
  frame->ExecuteJavaScriptInIsolatedWorld(
      kReadingCopyScript,
      base::BindOnce(&ArchiveService::OnText, weak_factory_.GetWeakPtr(),
                     contents->GetWeakPtr(), url),
      ISOLATED_WORLD_ID_CHROME_INTERNAL);
}

void ArchiveService::OnText(base::WeakPtr<content::WebContents> contents,
                            GURL url,
                            base::Value text) {
  const std::string key = KeyFor(url);
  base::DictValue* fields = text.GetIfDict();
  // The tab went away or moved on: try again on a later visit.
  if (!fields || !contents || contents->GetLastCommittedURL() != url) {
    saving_.erase(key);
    return;
  }
  base::DictValue record;
  record.Set("url", url.spec());
  for (const char* field : {"title", "description", "lang", "text"}) {
    const std::string* value = fields->FindString(field);
    record.Set(field, value ? *value : std::string());
  }
  // Milliseconds since 1970, like JavaScript's Date.now().
  record.Set("saved_at", static_cast<double>(
                             base::Time::Now().InMillisecondsSinceUnixEpoch()));
  record.Set("page", key + kPageExtension);
  const std::string json = base::WriteJsonWithOptions(
                               record, base::JSONWriter::OPTIONS_PRETTY_PRINT)
                               .value_or(std::string());

  // The full page first, then the text: a .json file means "saved".
  contents->GenerateMHTML(
      content::MHTMLGenerationParams(dir_.AppendASCII(key + kPageExtension)),
      base::BindOnce(
          [](scoped_refptr<base::SequencedTaskRunner> runner,
             base::FilePath file, std::string json,
             base::OnceCallback<void(bool, bool)> done, int64_t size) {
            // Keep the reading copy even if the full page couldn't be saved.
            runner->PostTaskAndReplyWithResult(
                FROM_HERE, base::BindOnce(&WriteText, file, json),
                base::BindOnce(std::move(done), size >= 0));
          },
          file_task_runner_, dir_.AppendASCII(key + kTextExtension), json,
          base::BindOnce(&ArchiveService::OnSaved,
                         weak_factory_.GetWeakPtr(), key)));
}

void ArchiveService::OnSaved(std::string key, bool has_page, bool saved) {
  saving_.erase(key);
  if (saved) {
    saved_.insert(key);
    if (has_page) {
      pages_.insert(key);
    }
  }
}

void ArchiveService::BookmarkNodeAdded(const bookmarks::BookmarkNode* parent,
                                       size_t index,
                                       bool added_by_user) {
  const bookmarks::BookmarkNode* node = parent->children()[index].get();
  if (!node->is_url() || !CanSave(node->url())) {
    return;
  }
  // Usually the page is open: the user just bookmarked it.
  const std::string key = KeyFor(node->url());
  ProfileBrowserCollection::GetForProfile(profile_)->ForEach(
      [&](BrowserWindowInterface* browser) {
        TabStripModel* model = browser->GetTabStripModel();
        for (int i = 0; i < model->count(); ++i) {
          content::WebContents* contents =
              model->GetTabAtIndex(i)->GetContents();
          if (KeyFor(contents->GetLastCommittedURL()) == key) {
            MaybeSave(contents);
            return false;
          }
        }
        return true;
      });
}

void ArchiveService::BookmarkNodeRemoved(
    const bookmarks::BookmarkNode* parent,
    size_t old_index,
    const bookmarks::BookmarkNode* node,
    const std::set<GURL>& no_longer_bookmarked,
    const base::Location& location) {
  Forget(no_longer_bookmarked);
}

void ArchiveService::BookmarkAllUserNodesRemoved(
    const std::set<GURL>& removed_urls,
    const base::Location& location) {
  Forget(removed_urls);
}

void ArchiveService::Forget(const std::set<GURL>& urls) {
  std::vector<std::string> keys;
  for (const GURL& url : urls) {
    // Still bookmarked another way (say, with a #fragment): keep it.
    if (!CanSave(url) || bookmarks_->IsBookmarked(url.GetWithoutRef())) {
      continue;
    }
    const std::string key = KeyFor(url);
    pages_.erase(key);
    if (saved_.erase(key)) {
      keys.push_back(key);
    }
  }
  if (!keys.empty()) {
    file_task_runner_->PostTask(
        FROM_HERE, base::BindOnce(&DeleteFiles, dir_, std::move(keys)));
  }
}

}  // namespace lunar
