// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/mcp/lunar_mcp_server.h"

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "base/rand_util.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/threading/sequence_bound.h"
#include "base/time/time.h"
#include "base/types/expected.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_muted_utils.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/browser/bookmark_node.h"
#include "components/bookmarks/browser/bookmark_utils.h"
#include "components/bookmarks/common/bookmark_metrics.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "components/sessions/core/session_id.h"
#include "components/tab_groups/tab_group_color.h"
#include "components/tab_groups/tab_group_visual_data.h"
#include "components/tabs/public/tab_group.h"
#include "components/tabs/public/tab_interface.h"
#include "components/url_formatter/url_fixer.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "net/base/net_errors.h"
#include "net/http/http_status_code.h"
#include "net/log/net_log_source.h"
#include "net/server/http_server.h"
#include "net/server/http_server_request_info.h"
#include "net/server/http_server_response_info.h"
#include "net/socket/tcp_server_socket.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "ui/base/base_window.h"
#include "ui/base/page_transition_types.h"
#include "ui/gfx/range/range.h"
#include "url/gurl.h"

namespace lunar {

BASE_FEATURE(kLunarMcpServer, base::FEATURE_DISABLED_BY_DEFAULT);

namespace {

constexpr uint16_t kPort = 47137;
constexpr char kTokenFile[] = "Lunar MCP Token";
constexpr char kAuditFile[] = "Lunar MCP Audit.log";
constexpr char kProtocolVersion[] = "2025-06-18";
// Longest metadata value handed out.
constexpr size_t kMaxValueLength = 500;
// Most bookmarks handed out at once.
constexpr size_t kMaxBookmarks = 500;
// Most tabs opened at once.
constexpr size_t kMaxOpenTabs = 10;

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("lunar_mcp_server", R"(
      semantics {
        sender: "Lunar MCP server"
        description:
          "Answers MCP requests from local clients (AI tools the user set up) "
          "about the user's open tabs, on 127.0.0.1 only."
        trigger: "A local MCP client sends a request with a profile's token."
        data: "Tab titles, URLs, folders and page <head> metadata."
        destination: LOCAL
      }
      policy {
        cookies_allowed: NO
        setting: "Off unless the LunarMcpServer feature is enabled."
        policy_exception_justification: "Local only, opt-in."
      })");

// Replies to an HTTP request: status and JSON body, or no body.
using Reply = base::OnceCallback<void(int status, std::string body)>;

// ---------------------------------------------------------------------------
// The HTTP side, on the IO thread.

class ServerCore : public net::HttpServer::Delegate {
 public:
  using Handler =
      base::RepeatingCallback<void(std::string token, std::string body, Reply)>;

  // `handler` runs on the UI thread.
  explicit ServerCore(Handler handler) : handler_(std::move(handler)) {
    auto socket =
        std::make_unique<net::TCPServerSocket>(nullptr, net::NetLogSource());
    if (socket->ListenWithAddressAndPort("127.0.0.1", kPort, /*backlog=*/10) !=
        net::OK) {
      LOG(ERROR) << "Lunar MCP: can't listen on 127.0.0.1:" << kPort;
      return;
    }
    server_ = std::make_unique<net::HttpServer>(std::move(socket), this);
  }

  // net::HttpServer::Delegate:
  void OnConnect(int connection_id) override {}
  void OnHttpRequest(int connection_id,
                     const net::HttpServerRequestInfo& info) override {
    // Web pages can't use this server: browsers always send Origin, local MCP
    // clients don't, and a Host other than ours means DNS rebinding.
    const std::string host = info.GetHeaderValue("host");
    const std::string port = base::NumberToString(kPort);
    if (!info.GetHeaderValue("origin").empty() ||
        (host != "127.0.0.1:" + port && host != "localhost:" + port)) {
      Send(connection_id, net::HTTP_FORBIDDEN, std::string());
      return;
    }
    if (info.path != "/mcp") {
      Send(connection_id, net::HTTP_NOT_FOUND, std::string());
      return;
    }
    if (info.method != "POST") {
      // No server-initiated messages, so no event stream to GET.
      Send(connection_id, net::HTTP_METHOD_NOT_ALLOWED, std::string());
      return;
    }
    const std::string auth = info.GetHeaderValue("authorization");
    std::string token;
    if (base::StartsWith(auth, "Bearer ")) {
      token = auth.substr(7);
    }
    handler_.Run(std::move(token), info.data,
                 base::BindPostTask(
                     base::SequencedTaskRunner::GetCurrentDefault(),
                     base::BindOnce(&ServerCore::Send,
                                    weak_factory_.GetWeakPtr(), connection_id)));
  }
  void OnWebSocketRequest(int connection_id,
                          const net::HttpServerRequestInfo& info) override {
    Send(connection_id, net::HTTP_NOT_FOUND, std::string());
  }
  void OnWebSocketMessage(int connection_id, std::string data) override {}
  void OnClose(int connection_id) override {}

 private:
  void Send(int connection_id, int status, std::string body) {
    if (!server_) {
      return;
    }
    net::HttpServerResponseInfo response(
        static_cast<net::HttpStatusCode>(status));
    if (body.empty()) {
      response.SetContentHeaders(0, "text/plain");
    } else {
      response.SetBody(body, "application/json");
    }
    server_->SendResponse(connection_id, response, kTrafficAnnotation);
  }

  Handler handler_;
  std::unique_ptr<net::HttpServer> server_;
  base::WeakPtrFactory<ServerCore> weak_factory_{this};
};

// ---------------------------------------------------------------------------
// Tokens and audit log, on a blocking pool.

// Reads or creates each profile's token. Returns token -> profile dir.
std::map<std::string, base::FilePath> EnsureTokens(
    std::vector<base::FilePath> profile_dirs) {
  std::map<std::string, base::FilePath> tokens;
  for (const auto& dir : profile_dirs) {
    const base::FilePath file = dir.Append(kTokenFile);
    std::string token;
    base::ReadFileToString(file, &token);
    token = std::string(base::TrimWhitespaceASCII(token, base::TRIM_ALL));
    if (token.size() < 32) {
      token = base::ToLowerASCII(base::HexEncode(base::RandBytesAsString(32)));
      if (!base::WriteFile(file, token)) {
        LOG(ERROR) << "Lunar MCP: can't write " << file;
        continue;
      }
#if BUILDFLAG(IS_POSIX)
      base::SetPosixFilePermissions(file, 0600);
#endif
    }
    tokens[token] = dir;
  }
  return tokens;
}

void Audit(const base::FilePath& profile_dir, std::string line) {
  base::ThreadPool::PostTask(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
      base::BindOnce(
          [](base::FilePath file, std::string line) {
            // AppendToFile() doesn't create the file.
            if (base::PathExists(file)) {
              base::AppendToFile(file, line);
              return;
            }
            base::WriteFile(file, line);
#if BUILDFLAG(IS_POSIX)
            base::SetPosixFilePermissions(file, 0600);
#endif
          },
          profile_dir.Append(kAuditFile),
          base::NumberToString(
              base::Time::Now().InMillisecondsSinceUnixEpoch()) +
              " " + line + "\n"));
}

// ---------------------------------------------------------------------------
// The tools, on the UI thread.

// The data gate: sites the user never wants handed out.
bool IsBlocked(Profile* profile, const GURL& url) {
  const std::string_view host = url.host();
  for (const base::Value& entry : profile->GetPrefs()->GetList(
           kBlockedSitesPref)) {
    const std::string* blocked = entry.GetIfString();
    if (blocked && !blocked->empty() &&
        (host == *blocked || host.ends_with("." + *blocked))) {
      return true;
    }
  }
  return false;
}

std::string ColorName(tab_groups::TabGroupColorId color) {
  switch (color) {
    case tab_groups::TabGroupColorId::kBlue:
      return "blue";
    case tab_groups::TabGroupColorId::kRed:
      return "red";
    case tab_groups::TabGroupColorId::kYellow:
      return "yellow";
    case tab_groups::TabGroupColorId::kGreen:
      return "green";
    case tab_groups::TabGroupColorId::kPink:
      return "pink";
    case tab_groups::TabGroupColorId::kPurple:
      return "purple";
    case tab_groups::TabGroupColorId::kCyan:
      return "cyan";
    case tab_groups::TabGroupColorId::kOrange:
      return "orange";
    default:
      return "grey";
  }
}

std::optional<base::DictValue> FolderJson(TabStripModel* model,
                                          tabs::TabInterface* tab) {
  const auto group = tab->GetGroup();
  if (!group) {
    return std::nullopt;
  }
  const tab_groups::TabGroupVisualData* visuals =
      model->group_model()->GetTabGroup(*group)->visual_data();
  return base::DictValue()
      .Set("id", group->ToString())
      .Set("title", visuals->title())
      .Set("color", ColorName(visuals->color()));
}

base::DictValue TabJson(BrowserWindowInterface* browser,
                        tabs::TabInterface* tab) {
  content::WebContents* contents = tab->GetContents();
  base::DictValue json;
  json.Set("id", tab->GetHandle().raw_value());
  json.Set("title", contents->GetTitle());
  json.Set("url", contents->GetLastCommittedURL().spec());
  json.Set("window_id", browser->GetSessionID().id());
  json.Set("active", tab->IsActivated());
  json.Set("pinned", tab->IsPinned());
  json.Set("audible", contents->IsCurrentlyAudible());
  // How long since the user last looked at it; 0 for the tab on screen.
  json.Set("idle_minutes",
           tab->IsActivated()
               ? 0
               : static_cast<int>(std::max<int64_t>(
                     0, (base::Time::Now() - contents->GetLastActiveTime())
                            .InMinutes())));
  if (auto folder = FolderJson(browser->GetTabStripModel(), tab)) {
    json.Set("folder", std::move(*folder));
  }
  return json;
}

// Calls `visit` for every tab of `profile` that isn't blocked.
template <typename Visit>
void ForEachTab(Profile* profile, Visit visit) {
  ProfileBrowserCollection::GetForProfile(profile)->ForEach(
      [&](BrowserWindowInterface* browser) {
        TabStripModel* model = browser->GetTabStripModel();
        for (int i = 0; i < model->count(); ++i) {
          tabs::TabInterface* tab = model->GetTabAtIndex(i);
          if (!IsBlocked(profile, tab->GetContents()->GetLastCommittedURL())) {
            visit(browser, tab);
          }
        }
        return true;
      });
}

base::DictValue DataRules(Profile* profile) {
  return base::DictValue()
      .Set("allow_cloud_ai",
           profile->GetPrefs()->GetBoolean(kAllowCloudAIPref))
      .Set("blocked_sites",
           profile->GetPrefs()->GetList(kBlockedSitesPref).Clone());
}

base::ListValue ListTabs(Profile* profile) {
  base::ListValue tabs;
  ForEachTab(profile, [&](BrowserWindowInterface* browser,
                          tabs::TabInterface* tab) {
    tabs.Append(TabJson(browser, tab));
  });
  return tabs;
}

base::ListValue ListFolders(Profile* profile) {
  std::map<std::string, base::DictValue> folders;
  ForEachTab(profile, [&](BrowserWindowInterface* browser,
                          tabs::TabInterface* tab) {
    auto folder = FolderJson(browser->GetTabStripModel(), tab);
    if (!folder) {
      return;
    }
    const std::string id = *folder->FindString("id");
    auto [it, added] = folders.try_emplace(id, std::move(*folder));
    if (added) {
      it->second.Set("window_id", browser->GetSessionID().id());
      it->second.Set("tab_count", 0);
    }
    it->second.Set("tab_count", *it->second.FindInt("tab_count") + 1);
  });
  base::ListValue list;
  for (auto& [id, folder] : folders) {
    list.Append(std::move(folder));
  }
  return list;
}

void AddBookmarks(Profile* profile,
                  const bookmarks::BookmarkNode* folder,
                  const std::u16string& path,
                  base::ListValue& out) {
  for (const auto& child : folder->children()) {
    if (out.size() >= kMaxBookmarks) {
      return;
    }
    if (child->is_folder()) {
      AddBookmarks(profile, child.get(),
                   path.empty() ? child->GetTitle()
                                : path + u" / " + child->GetTitle(),
                   out);
    } else if (!IsBlocked(profile, child->url())) {
      out.Append(base::DictValue()
                     .Set("id", static_cast<int>(child->id()))
                     .Set("title", child->GetTitle())
                     .Set("url", child->url().spec())
                     .Set("folder", path));
    }
  }
}

std::optional<base::ListValue> ListBookmarks(Profile* profile) {
  bookmarks::BookmarkModel* model =
      BookmarkModelFactory::GetForBrowserContext(profile);
  if (!model || !model->loaded()) {
    return std::nullopt;
  }
  base::ListValue bookmarks;
  AddBookmarks(profile, model->bookmark_bar_node(), u"Bookmarks bar",
               bookmarks);
  AddBookmarks(profile, model->other_node(), u"Other bookmarks", bookmarks);
  return bookmarks;
}

bookmarks::BookmarkModel* LoadedBookmarks(Profile* profile) {
  bookmarks::BookmarkModel* model =
      BookmarkModelFactory::GetForBrowserContext(profile);
  return model && model->loaded() ? model : nullptr;
}

void AddBookmarkFolders(const bookmarks::BookmarkNode* folder,
                        const std::u16string& path,
                        base::ListValue& out) {
  out.Append(base::DictValue()
                 .Set("id", static_cast<int>(folder->id()))
                 .Set("path", path));
  for (const auto& child : folder->children()) {
    if (child->is_folder() && out.size() < kMaxBookmarks) {
      AddBookmarkFolders(child.get(), path + u" / " + child->GetTitle(), out);
    }
  }
}

std::optional<base::ListValue> ListBookmarkFolders(Profile* profile) {
  bookmarks::BookmarkModel* model = LoadedBookmarks(profile);
  if (!model) {
    return std::nullopt;
  }
  base::ListValue folders;
  AddBookmarkFolders(model->bookmark_bar_node(), u"Bookmarks bar", folders);
  AddBookmarkFolders(model->other_node(), u"Other bookmarks", folders);
  return folders;
}

// Reads only <head> metadata that describes the page; nothing from the body.
constexpr char16_t kHeadMetadataScript[] = uR"((() => {
  const head = document.head;
  const meta = (selector) =>
      head?.querySelector(selector)?.getAttribute('content') ?? undefined;
  return {
    description: meta('meta[name="description"]'),
    keywords: meta('meta[name="keywords"]'),
    og_title: meta('meta[property="og:title"]'),
    og_description: meta('meta[property="og:description"]'),
    og_site_name: meta('meta[property="og:site_name"]'),
    og_type: meta('meta[property="og:type"]'),
    canonical: head?.querySelector('link[rel="canonical"]')?.href ?? undefined,
    lang: document.documentElement.lang || undefined,
  };
})())";

using ToolCallback = BrowserToolCallback;

void GetTabDetails(Profile* profile, int tab_id, ToolCallback callback) {
  tabs::TabInterface* found = nullptr;
  BrowserWindowInterface* found_browser = nullptr;
  ForEachTab(profile, [&](BrowserWindowInterface* browser,
                          tabs::TabInterface* tab) {
    if (tab->GetHandle().raw_value() == tab_id) {
      found = tab;
      found_browser = browser;
    }
  });
  if (!found) {
    std::move(callback).Run(
        base::Value("No such tab. Call list_tabs to get tab ids."), true);
    return;
  }
  base::DictValue details = TabJson(found_browser, found);
  content::RenderFrameHost* frame =
      found->GetContents()->GetPrimaryMainFrame();
  if (!frame || !frame->IsRenderFrameLive()) {
    // Not loaded (e.g. asleep): title and URL are all there is.
    std::move(callback).Run(base::Value(std::move(details)), false);
    return;
  }
  frame->ExecuteJavaScriptInIsolatedWorld(
      kHeadMetadataScript,
      base::BindOnce(
          [](base::DictValue details, ToolCallback callback,
             base::Value result) {
            base::DictValue metadata;
            if (result.is_dict()) {
              for (auto [key, value] : result.GetDict()) {
                if (value.is_string()) {
                  std::string text = value.GetString();
                  if (text.size() > kMaxValueLength) {
                    text.resize(kMaxValueLength);
                  }
                  metadata.Set(key, text);
                }
              }
            }
            details.Set("metadata", std::move(metadata));
            std::move(callback).Run(base::Value(std::move(details)), false);
          },
          std::move(details), std::move(callback)),
      ISOLATED_WORLD_ID_CHROME_INTERNAL);
}

// ---------------------------------------------------------------------------
// Changes. MCP clients ask the user before calling these (Rover shows a
// confirmation card); blocked sites are never touched or opened.

using TabsByWindow =
    std::map<BrowserWindowInterface*, std::vector<tabs::TabInterface*>>;

TabsByWindow FindTabs(Profile* profile, const base::ListValue& ids) {
  std::set<int> wanted;
  for (const auto& id : ids) {
    if (id.is_int()) {
      wanted.insert(id.GetInt());
    }
  }
  TabsByWindow found;
  ForEachTab(profile, [&](BrowserWindowInterface* browser,
                          tabs::TabInterface* tab) {
    if (wanted.contains(tab->GetHandle().raw_value())) {
      found[browser].push_back(tab);
    }
  });
  return found;
}

base::DictValue CloseTabs(Profile* profile, const base::ListValue& ids) {
  int closed = 0;
  for (const auto& [browser, found_tabs] : FindTabs(profile, ids)) {
    TabStripModel* model = browser->GetTabStripModel();
    std::vector<int> indices;
    for (tabs::TabInterface* tab : found_tabs) {
      indices.push_back(model->GetIndexOfTab(tab));
    }
    // Highest first, so the other indices stay valid.
    std::ranges::sort(indices, std::greater<>());
    for (int index : indices) {
      model->CloseWebContentsAt(index, TabCloseTypes::CLOSE_USER_GESTURE |
                                           TabCloseTypes::
                                               CLOSE_CREATE_HISTORICAL_TAB);
      ++closed;
    }
  }
  return base::DictValue().Set("closed", closed);
}

bool ActivateTab(Profile* profile, int id) {
  const TabsByWindow found = FindTabs(profile, base::ListValue().Append(id));
  if (found.empty()) {
    return false;
  }
  const auto& [browser, found_tabs] = *found.begin();
  TabStripModel* model = browser->GetTabStripModel();
  model->ActivateTabAt(model->GetIndexOfTab(found_tabs.front()));
  browser->GetWindow()->Activate();
  return true;
}

// Moves tabs into the window's folder called `folder` (any case), or a new
// one. Pinned tabs can't be in folders and stay put.
base::DictValue MoveTabsToFolder(Profile* profile,
                                 const base::ListValue& ids,
                                 const std::string& folder) {
  const std::u16string title = base::UTF8ToUTF16(folder);
  int moved = 0;
  for (const auto& [browser, found_tabs] : FindTabs(profile, ids)) {
    TabStripModel* model = browser->GetTabStripModel();
    std::vector<tabs::TabHandle> handles;
    for (tabs::TabInterface* tab : found_tabs) {
      if (!tab->IsPinned()) {
        handles.push_back(tab->GetHandle());
      }
    }
    if (handles.empty() || !model->group_model()) {
      continue;
    }
    std::optional<tab_groups::TabGroupId> group;
    for (const auto& id : model->group_model()->ListTabGroups()) {
      if (base::ToLowerASCII(
              model->group_model()->GetTabGroup(id)->visual_data()->title()) ==
          base::ToLowerASCII(title)) {
        group = id;
        break;
      }
    }
    if (group) {
      model->AddToExistingGroup(handles, *group);
    } else {
      group = model->AddToNewGroup(handles);
      model->ChangeTabGroupVisuals(
          *group, tab_groups::TabGroupVisualData(
                      title, tab_groups::TabGroupColorId::kBlue));
    }
    moved += handles.size();
  }
  return base::DictValue().Set("moved", moved);
}

using ToolResult = base::expected<base::DictValue, std::string>;

// A URL for what the user would type in the address bar: a web address, or
// else a search with the default search engine.
GURL UrlFor(Profile* profile, const std::string& input) {
  const std::string text(base::TrimWhitespaceASCII(input, base::TRIM_ALL));
  if (text.empty()) {
    return GURL();
  }
  if (text.find(' ') == std::string::npos) {
    const GURL url = url_formatter::FixupURL(text, std::string());
    // "weather" would become http://weather/; only take real addresses.
    if (url.SchemeIsHTTPOrHTTPS() &&
        (text.find("://") != std::string::npos ||
         url.host().find('.') != std::string_view::npos)) {
      return url;
    }
  }
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(profile);
  const TemplateURL* engine =
      service ? service->GetDefaultSearchProvider() : nullptr;
  if (!engine) {
    return GURL();
  }
  return GURL(engine->url_ref().ReplaceSearchTerms(
      TemplateURLRef::SearchTermsArgs(base::UTF8ToUTF16(text)),
      service->search_terms_data()));
}

// Opens web addresses or searches in new tabs; the first one is shown.
ToolResult OpenTabs(Profile* profile, const base::ListValue& inputs) {
  std::vector<GURL> urls;
  for (const auto& input : inputs) {
    if (!input.is_string()) {
      continue;
    }
    GURL url = UrlFor(profile, input.GetString());
    if (url.SchemeIsHTTPOrHTTPS() && !IsBlocked(profile, url)) {
      urls.push_back(std::move(url));
    }
  }
  if (urls.empty()) {
    return base::unexpected("Nothing to open: give web addresses or search "
                            "words.");
  }
  if (urls.size() > kMaxOpenTabs) {
    urls.resize(kMaxOpenTabs);
  }
  for (size_t i = 0; i < urls.size(); ++i) {
    NavigateParams params(profile, urls[i], ui::PAGE_TRANSITION_LINK);
    params.disposition =
        i == 0 ? ui::mojom::WindowOpenDisposition::kNewForegroundTab
               : ui::mojom::WindowOpenDisposition::kNewBackgroundTab;
    params.window_action = NavigateParams::WindowAction::kShowWindow;
    Navigate(&params);
  }
  return base::DictValue().Set("opened", static_cast<int>(urls.size()));
}

// Pins, mutes, reloads or takes tabs out of their folder.
ToolResult UpdateTabs(Profile* profile,
                      const base::ListValue& ids,
                      const base::DictValue& args) {
  const std::optional<bool> pinned = args.FindBool("pinned");
  const std::optional<bool> muted = args.FindBool("muted");
  const bool reload = args.FindBool("reload").value_or(false);
  const bool leave_folder = args.FindBool("leave_folder").value_or(false);
  if (!pinned && !muted && !reload && !leave_folder) {
    return base::unexpected(
        "Say what to change: pinned, muted, reload or leave_folder.");
  }
  int changed = 0;
  for (const auto& [browser, found_tabs] : FindTabs(profile, ids)) {
    TabStripModel* model = browser->GetTabStripModel();
    std::vector<tabs::TabHandle> handles;
    std::vector<tabs::TabHandle> grouped;
    for (tabs::TabInterface* tab : found_tabs) {
      handles.push_back(tab->GetHandle());
      if (tab->GetGroup()) {
        grouped.push_back(tab->GetHandle());
      }
    }
    if (leave_folder && !grouped.empty() && model->SupportsTabGroups()) {
      model->RemoveFromGroup(grouped);
    }
    for (const tabs::TabHandle& handle : handles) {
      tabs::TabInterface* tab = handle.Get();
      if (!tab) {
        continue;
      }
      if (pinned) {
        model->SetTabPinned(handle, *pinned);
      }
      if (muted) {
        SetTabAudioMuted(tab->GetContents(), *muted,
                         TabMutedReason::kAudioIndicator, std::string());
      }
      if (reload) {
        tab->GetContents()->GetController().Reload(content::ReloadType::NORMAL,
                                                   /*check_for_repost=*/true);
      }
      ++changed;
    }
  }
  return base::DictValue().Set("changed", changed);
}

std::optional<tab_groups::TabGroupColorId> ColorFromName(
    const std::string& name) {
  for (auto color : {tab_groups::TabGroupColorId::kGrey,
                     tab_groups::TabGroupColorId::kBlue,
                     tab_groups::TabGroupColorId::kRed,
                     tab_groups::TabGroupColorId::kYellow,
                     tab_groups::TabGroupColorId::kGreen,
                     tab_groups::TabGroupColorId::kPink,
                     tab_groups::TabGroupColorId::kPurple,
                     tab_groups::TabGroupColorId::kCyan,
                     tab_groups::TabGroupColorId::kOrange}) {
    if (ColorName(color) == base::ToLowerASCII(name)) {
      return color;
    }
  }
  return std::nullopt;
}

// Renames or recolors a tab folder, or ungroups it (its tabs stay open).
ToolResult UpdateFolder(Profile* profile,
                        const std::string& folder_id,
                        const base::DictValue& args) {
  const std::string* title = args.FindString("title");
  const std::string* color_name = args.FindString("color");
  const bool ungroup = args.FindBool("ungroup").value_or(false);
  std::optional<tab_groups::TabGroupColorId> color;
  if (color_name) {
    color = ColorFromName(*color_name);
    if (!color) {
      return base::unexpected(
          "Unknown color; use grey, blue, red, yellow, green, pink, purple, "
          "cyan or orange.");
    }
  }
  if (!title && !color && !ungroup) {
    return base::unexpected("Say what to change: title, color or ungroup.");
  }
  bool found = false;
  ProfileBrowserCollection::GetForProfile(profile)->ForEach(
      [&](BrowserWindowInterface* browser) {
        TabStripModel* model = browser->GetTabStripModel();
        auto* groups = model->group_model();
        if (!groups) {
          return true;
        }
        for (const tab_groups::TabGroupId& group : groups->ListTabGroups()) {
          if (group.ToString() != folder_id) {
            continue;
          }
          found = true;
          const auto* tab_group = groups->GetTabGroup(group);
          if (title || color) {
            const tab_groups::TabGroupVisualData* visuals =
                tab_group->visual_data();
            model->ChangeTabGroupVisuals(
                group, tab_groups::TabGroupVisualData(
                           title ? base::UTF8ToUTF16(*title) : visuals->title(),
                           color.value_or(visuals->color()),
                           visuals->is_collapsed()));
          }
          if (ungroup) {
            const gfx::Range range = tab_group->ListTabs();
            std::vector<int> indices;
            for (uint32_t i = range.start(); i < range.end(); ++i) {
              indices.push_back(static_cast<int>(i));
            }
            model->RemoveFromGroup(indices);
          }
          return false;
        }
        return true;
      });
  if (!found) {
    return base::unexpected("No such folder.");
  }
  return base::DictValue().Set("updated", true);
}

bool HoldsBlockedSite(Profile* profile, const bookmarks::BookmarkNode* node) {
  if (node->is_url()) {
    return IsBlocked(profile, node->url());
  }
  return std::ranges::any_of(node->children(), [&](const auto& child) {
    return HoldsBlockedSite(profile, child.get());
  });
}

bool InListedRoots(bookmarks::BookmarkModel* model,
                   const bookmarks::BookmarkNode* node) {
  return node->HasAncestor(model->bookmark_bar_node()) ||
         node->HasAncestor(model->other_node());
}

// A bookmark or bookmark folder the tools may change: one that
// list_bookmarks and list_bookmark_folders show, holding no blocked site.
const bookmarks::BookmarkNode* FindBookmark(Profile* profile,
                                            bookmarks::BookmarkModel* model,
                                            std::optional<int> id) {
  const bookmarks::BookmarkNode* node =
      id ? bookmarks::GetBookmarkNodeByID(model, *id) : nullptr;
  if (!node || model->is_permanent_node(node) || !InListedRoots(model, node) ||
      HoldsBlockedSite(profile, node)) {
    return nullptr;
  }
  return node;
}

// A folder to put bookmarks in; Other bookmarks when `id` is missing.
const bookmarks::BookmarkNode* FindBookmarkFolder(
    bookmarks::BookmarkModel* model,
    std::optional<int> id) {
  if (!id) {
    return model->other_node();
  }
  const bookmarks::BookmarkNode* node =
      bookmarks::GetBookmarkNodeByID(model, *id);
  if (!node || !node->is_folder() || !InListedRoots(model, node)) {
    return nullptr;
  }
  return node;
}

ToolResult AddBookmark(Profile* profile, const base::DictValue& args) {
  bookmarks::BookmarkModel* model = LoadedBookmarks(profile);
  if (!model) {
    return base::unexpected("Bookmarks aren't loaded yet.");
  }
  GURL url;
  std::u16string title;
  if (const std::optional<int> tab_id = args.FindInt("tab_id")) {
    const TabsByWindow found =
        FindTabs(profile, base::ListValue().Append(*tab_id));
    if (found.empty()) {
      return base::unexpected("No such tab.");
    }
    content::WebContents* contents =
        found.begin()->second.front()->GetContents();
    url = contents->GetLastCommittedURL();
    title = contents->GetTitle();
  } else if (const std::string* text = args.FindString("url")) {
    url = url_formatter::FixupURL(*text, std::string());
  }
  if (!url.SchemeIsHTTPOrHTTPS() || IsBlocked(profile, url)) {
    return base::unexpected("Give a web address or a tab_id.");
  }
  if (const std::string* custom = args.FindString("title");
      custom && !custom->empty()) {
    title = base::UTF8ToUTF16(*custom);
  }
  if (title.empty()) {
    title = base::UTF8ToUTF16(url.host());
  }
  const bookmarks::BookmarkNode* folder =
      FindBookmarkFolder(model, args.FindInt("folder_id"));
  if (!folder) {
    return base::unexpected("No such bookmark folder.");
  }
  const bookmarks::BookmarkNode* node =
      model->AddNewURL(folder, folder->children().size(), title, url);
  return base::DictValue().Set("id", static_cast<int>(node->id()));
}

ToolResult CreateBookmarkFolder(Profile* profile,
                                const base::DictValue& args) {
  bookmarks::BookmarkModel* model = LoadedBookmarks(profile);
  if (!model) {
    return base::unexpected("Bookmarks aren't loaded yet.");
  }
  const std::string* title = args.FindString("title");
  if (!title || title->empty()) {
    return base::unexpected("title is required.");
  }
  const bookmarks::BookmarkNode* parent =
      FindBookmarkFolder(model, args.FindInt("parent_id"));
  if (!parent) {
    return base::unexpected("No such bookmark folder.");
  }
  const bookmarks::BookmarkNode* node = model->AddFolder(
      parent, parent->children().size(), base::UTF8ToUTF16(*title));
  return base::DictValue().Set("id", static_cast<int>(node->id()));
}

// Renames a bookmark or folder, changes a bookmark's URL, or moves either.
ToolResult UpdateBookmark(Profile* profile, const base::DictValue& args) {
  bookmarks::BookmarkModel* model = LoadedBookmarks(profile);
  if (!model) {
    return base::unexpected("Bookmarks aren't loaded yet.");
  }
  const bookmarks::BookmarkNode* node =
      FindBookmark(profile, model, args.FindInt("id"));
  if (!node) {
    return base::unexpected("No such bookmark.");
  }
  const std::string* title = args.FindString("title");
  const std::string* url_text = node->is_url() ? args.FindString("url")
                                               : nullptr;
  const std::optional<int> folder_id = args.FindInt("folder_id");
  GURL url;
  if (url_text) {
    url = url_formatter::FixupURL(*url_text, std::string());
    if (!url.SchemeIsHTTPOrHTTPS() || IsBlocked(profile, url)) {
      return base::unexpected("That isn't a web address.");
    }
  }
  const bookmarks::BookmarkNode* folder =
      folder_id ? FindBookmarkFolder(model, folder_id) : nullptr;
  if (folder_id && (!folder || folder->HasAncestor(node))) {
    return base::unexpected("Can't move it there.");
  }
  if (!title && !url_text && !folder) {
    return base::unexpected("Say what to change: title, url or folder_id.");
  }
  if (title && !title->empty()) {
    model->SetTitle(node, base::UTF8ToUTF16(*title),
                    bookmarks::metrics::BookmarkEditSource::kUser);
  }
  if (url_text) {
    model->SetURL(node, url, bookmarks::metrics::BookmarkEditSource::kUser);
  }
  if (folder && folder != node->parent()) {
    model->Move(node, folder, folder->children().size());
  }
  return base::DictValue().Set("updated", true);
}

ToolResult DeleteBookmarks(Profile* profile, const base::ListValue& ids) {
  bookmarks::BookmarkModel* model = LoadedBookmarks(profile);
  if (!model) {
    return base::unexpected("Bookmarks aren't loaded yet.");
  }
  int deleted = 0;
  // One at a time: deleting a folder deletes what's in it.
  for (const auto& id : ids) {
    const bookmarks::BookmarkNode* node = FindBookmark(
        profile, model, id.is_int() ? std::optional<int>(id.GetInt())
                                    : std::nullopt);
    if (node) {
      model->Remove(node, bookmarks::metrics::BookmarkEditSource::kUser,
                    FROM_HERE);
      ++deleted;
    }
  }
  return base::DictValue().Set("deleted", deleted);
}

base::DictValue TabIdsProperty(std::string description) {
  return base::DictValue()
      .Set("type", "array")
      .Set("items", base::DictValue().Set("type", "integer"))
      .Set("description", std::move(description));
}

base::DictValue Property(std::string type, std::string description) {
  return base::DictValue()
      .Set("type", std::move(type))
      .Set("description", std::move(description));
}

base::DictValue Tool(std::string name,
                     std::string description,
                     base::DictValue input_schema) {
  return base::DictValue()
      .Set("name", std::move(name))
      .Set("description", std::move(description))
      .Set("inputSchema", std::move(input_schema));
}

base::DictValue Schema(base::DictValue properties,
                       base::ListValue required = {}) {
  return base::DictValue()
      .Set("type", "object")
      .Set("properties", std::move(properties))
      .Set("required", std::move(required));
}

base::ListValue ToolDefinitions() {
  return base::ListValue()
      .Append(base::DictValue()
                  .Set("name", "list_tabs")
                  .Set("description",
                       "Lists the open tabs in this browser profile: id, "
                       "title, URL, window, folder, whether it's active, "
                       "pinned or playing audio, and idle_minutes since the "
                       "user last looked at it.")
                  .Set("inputSchema", Schema(base::DictValue())))
      .Append(base::DictValue()
                  .Set("name", "list_bookmarks")
                  .Set("description",
                       "Lists the user's bookmarks: id, title, URL and "
                       "folder path (at most 500).")
                  .Set("inputSchema", Schema(base::DictValue())))
      .Append(base::DictValue()
                  .Set("name", "list_folders")
                  .Set("description",
                       "Lists the tab folders (tab groups): id, title, color, "
                       "window and number of tabs.")
                  .Set("inputSchema", Schema(base::DictValue())))
      .Append(
          base::DictValue()
              .Set("name", "get_tab_details")
              .Set("description",
                   "What a tab is about: its title and URL plus the page's "
                   "<head> metadata (description, keywords, Open Graph, "
                   "canonical URL, language). Never the page's content.")
              .Set("inputSchema",
                   Schema(base::DictValue().Set(
                              "tab_id",
                              base::DictValue()
                                  .Set("type", "integer")
                                  .Set("description",
                                       "A tab id from list_tabs.")),
                          base::ListValue().Append("tab_id"))))
      .Append(base::DictValue()
                  .Set("name", "close_tabs")
                  .Set("description",
                       "Closes tabs (they stay in History). Ask the user "
                       "first.")
                  .Set("inputSchema",
                       Schema(base::DictValue().Set(
                                  "tab_ids",
                                  TabIdsProperty("Tab ids from list_tabs.")),
                              base::ListValue().Append("tab_ids"))))
      .Append(base::DictValue()
                  .Set("name", "switch_to_tab")
                  .Set("description", "Shows a tab and brings its window "
                                      "to the front.")
                  .Set("inputSchema",
                       Schema(base::DictValue().Set(
                                  "tab_id", base::DictValue()
                                                .Set("type", "integer")
                                                .Set("description",
                                                     "A tab id from "
                                                     "list_tabs.")),
                              base::ListValue().Append("tab_id"))))
      .Append(
          base::DictValue()
              .Set("name", "move_tabs_to_folder")
              .Set("description",
                   "Moves tabs into a tab folder (tab group) by name, "
                   "creating it if needed. Ask the user first.")
              .Set("inputSchema",
                   Schema(base::DictValue()
                              .Set("tab_ids",
                                   TabIdsProperty("Tab ids from list_tabs."))
                              .Set("folder",
                                   base::DictValue()
                                       .Set("type", "string")
                                       .Set("description", "Folder name.")),
                          base::ListValue().Append("tab_ids").Append(
                              "folder"))))
      .Append(Tool(
          "open_tabs",
          "Opens web addresses or searches (with the user's search engine) "
          "in new tabs, at most 10. Ask the user first.",
          Schema(base::DictValue().Set(
                     "urls",
                     base::DictValue()
                         .Set("type", "array")
                         .Set("items", base::DictValue().Set("type", "string"))
                         .Set("description",
                              "Web addresses, or words to search for.")),
                 base::ListValue().Append("urls"))))
      .Append(Tool(
          "update_tabs",
          "Pins or unpins, mutes or unmutes, reloads, or takes tabs out of "
          "their folder. Ask the user first.",
          Schema(base::DictValue()
                     .Set("tab_ids", TabIdsProperty("Tab ids from list_tabs."))
                     .Set("pinned", Property("boolean", "Pin (true) or unpin "
                                                        "(false)."))
                     .Set("muted", Property("boolean", "Mute (true) or unmute "
                                                       "(false)."))
                     .Set("reload", Property("boolean", "Reload them."))
                     .Set("leave_folder",
                          Property("boolean", "Take them out of their tab "
                                              "folder.")),
                 base::ListValue().Append("tab_ids"))))
      .Append(Tool(
          "update_folder",
          "Renames or recolors a tab folder, or ungroups it (its tabs stay "
          "open). To create a folder, use move_tabs_to_folder. Ask the user "
          "first.",
          Schema(base::DictValue()
                     .Set("folder_id",
                          Property("string", "A folder id from list_folders."))
                     .Set("title", Property("string", "New name."))
                     .Set("color",
                          Property("string",
                                   "grey, blue, red, yellow, green, pink, "
                                   "purple, cyan or orange."))
                     .Set("ungroup", Property("boolean", "Ungroup the folder; "
                                                         "its tabs stay open.")),
                 base::ListValue().Append("folder_id"))))
      .Append(Tool("get_data_rules",
                   "The user's data rules for this profile: whether a cloud "
                   "AI model may be used (allow_cloud_ai), and sites that "
                   "are never shared. Clients must follow them.",
                   Schema(base::DictValue())))
      .Append(Tool("list_bookmark_folders",
                   "Lists bookmark folders: id and path. Bookmarks bar and "
                   "Other bookmarks are included.",
                   Schema(base::DictValue())))
      .Append(Tool(
          "add_bookmark",
          "Bookmarks an open tab or a web address. Goes in Other bookmarks "
          "unless a folder is given. Ask the user first.",
          Schema(base::DictValue()
                     .Set("tab_id", Property("integer", "A tab id from "
                                                        "list_tabs."))
                     .Set("url", Property("string", "A web address, when "
                                                    "there's no tab_id."))
                     .Set("title", Property("string", "Optional name."))
                     .Set("folder_id",
                          Property("integer",
                                   "A folder id from list_bookmark_folders.")))))
      .Append(Tool(
          "create_bookmark_folder",
          "Creates a bookmark folder, in Other bookmarks unless a parent is "
          "given. Ask the user first.",
          Schema(base::DictValue()
                     .Set("title", Property("string", "Folder name."))
                     .Set("parent_id",
                          Property("integer",
                                   "A folder id from list_bookmark_folders.")),
                 base::ListValue().Append("title"))))
      .Append(Tool(
          "update_bookmark",
          "Renames a bookmark or bookmark folder, changes a bookmark's URL, "
          "or moves either into another folder. Ask the user first.",
          Schema(base::DictValue()
                     .Set("id", Property("integer",
                                         "A bookmark id from list_bookmarks, "
                                         "or a folder id from "
                                         "list_bookmark_folders."))
                     .Set("title", Property("string", "New name."))
                     .Set("url", Property("string", "New web address."))
                     .Set("folder_id",
                          Property("integer", "Folder to move it into.")),
                 base::ListValue().Append("id"))))
      .Append(Tool(
          "delete_bookmarks",
          "Deletes bookmarks or bookmark folders (a folder with everything "
          "in it). Ask the user first.",
          Schema(base::DictValue().Set(
                     "ids", base::DictValue()
                                .Set("type", "array")
                                .Set("items",
                                     base::DictValue().Set("type", "integer"))
                                .Set("description",
                                     "Bookmark or folder ids.")),
                 base::ListValue().Append("ids"))));
}

void RunResult(ToolCallback callback, ToolResult result) {
  if (result.has_value()) {
    std::move(callback).Run(base::Value(std::move(result.value())), false);
  } else {
    std::move(callback).Run(base::Value(std::move(result.error())), true);
  }
}

void CallTool(Profile* profile,
              const std::string& name,
              const base::DictValue* arguments,
              ToolCallback callback) {
  const base::DictValue no_arguments;
  const base::DictValue& args = arguments ? *arguments : no_arguments;
  if (name == "list_tabs") {
    std::move(callback).Run(base::Value(ListTabs(profile)), false);
  } else if (name == "list_bookmarks") {
    if (auto bookmarks = ListBookmarks(profile)) {
      std::move(callback).Run(base::Value(std::move(*bookmarks)), false);
    } else {
      std::move(callback).Run(base::Value("Bookmarks aren't loaded yet."),
                              true);
    }
  } else if (name == "list_folders") {
    std::move(callback).Run(base::Value(ListFolders(profile)), false);
  } else if (name == "get_tab_details") {
    const std::optional<int> tab_id =
        arguments ? arguments->FindInt("tab_id") : std::nullopt;
    if (!tab_id) {
      std::move(callback).Run(base::Value("tab_id is required."), true);
      return;
    }
    GetTabDetails(profile, *tab_id, std::move(callback));
  } else if (name == "close_tabs" || name == "move_tabs_to_folder") {
    const base::ListValue* ids =
        arguments ? arguments->FindList("tab_ids") : nullptr;
    const std::string* folder =
        arguments ? arguments->FindString("folder") : nullptr;
    if (!ids || (name == "move_tabs_to_folder" &&
                 (!folder || folder->empty()))) {
      std::move(callback).Run(base::Value("Missing arguments."), true);
      return;
    }
    std::move(callback).Run(
        base::Value(name == "close_tabs"
                        ? CloseTabs(profile, *ids)
                        : MoveTabsToFolder(profile, *ids, *folder)),
        false);
  } else if (name == "switch_to_tab") {
    const std::optional<int> tab_id =
        arguments ? arguments->FindInt("tab_id") : std::nullopt;
    if (!tab_id || !ActivateTab(profile, *tab_id)) {
      std::move(callback).Run(
          base::Value("No such tab. Call list_tabs to get tab ids."), true);
      return;
    }
    std::move(callback).Run(base::Value("Done."), false);
  } else if (name == "get_data_rules") {
    std::move(callback).Run(base::Value(DataRules(profile)), false);
  } else if (name == "list_bookmark_folders") {
    if (auto folders = ListBookmarkFolders(profile)) {
      std::move(callback).Run(base::Value(std::move(*folders)), false);
    } else {
      std::move(callback).Run(base::Value("Bookmarks aren't loaded yet."),
                              true);
    }
  } else if (name == "open_tabs" || name == "update_tabs" ||
             name == "delete_bookmarks") {
    const base::ListValue* list = args.FindList(
        name == "open_tabs"     ? "urls"
        : name == "update_tabs" ? "tab_ids"
                                : "ids");
    if (!list) {
      std::move(callback).Run(base::Value("Missing arguments."), true);
      return;
    }
    RunResult(std::move(callback),
              name == "open_tabs"     ? OpenTabs(profile, *list)
              : name == "update_tabs" ? UpdateTabs(profile, *list, args)
                                      : DeleteBookmarks(profile, *list));
  } else if (name == "update_folder") {
    const std::string* folder_id = args.FindString("folder_id");
    RunResult(std::move(callback),
              folder_id ? UpdateFolder(profile, *folder_id, args)
                        : ToolResult(base::unexpected("folder_id is "
                                                      "required.")));
  } else if (name == "add_bookmark") {
    RunResult(std::move(callback), AddBookmark(profile, args));
  } else if (name == "create_bookmark_folder") {
    RunResult(std::move(callback), CreateBookmarkFolder(profile, args));
  } else if (name == "update_bookmark") {
    RunResult(std::move(callback), UpdateBookmark(profile, args));
  } else {
    std::move(callback).Run(base::Value("Unknown tool: " + name), true);
  }
}

// ---------------------------------------------------------------------------
// JSON-RPC, on the UI thread.

struct State {
  std::map<std::string, base::FilePath> tokens;
  base::SequenceBound<ServerCore> server;
};
State* g_state = nullptr;

void SendResult(Reply reply, base::Value id, base::Value result) {
  base::DictValue response;
  response.Set("jsonrpc", "2.0");
  response.Set("id", std::move(id));
  response.Set("result", std::move(result));
  std::move(reply).Run(net::HTTP_OK, base::WriteJson(response).value_or(""));
}

void SendError(Reply reply, base::Value id, int code, std::string message) {
  base::DictValue response;
  response.Set("jsonrpc", "2.0");
  response.Set("id", std::move(id));
  response.Set("error", base::DictValue()
                            .Set("code", code)
                            .Set("message", std::move(message)));
  std::move(reply).Run(net::HTTP_OK, base::WriteJson(response).value_or(""));
}

void HandleRequest(std::string token, std::string body, Reply reply) {
  if (!g_state || token.empty() || !g_state->tokens.contains(token)) {
    std::move(reply).Run(net::HTTP_UNAUTHORIZED, std::string());
    return;
  }
  const auto profile_dir = g_state->tokens.find(token);
  std::optional<base::DictValue> request =
      base::JSONReader::ReadDict(body, base::JSON_PARSE_RFC);
  if (!request) {
    SendError(std::move(reply), base::Value(), -32700, "Parse error");
    return;
  }
  const std::string* method = request->FindString("method");
  const base::Value* id = request->Find("id");
  if (!id) {
    // A notification, such as notifications/initialized: nothing to answer.
    std::move(reply).Run(net::HTTP_ACCEPTED, std::string());
    return;
  }
  if (!method) {
    SendError(std::move(reply), id->Clone(), -32600, "Invalid request");
    return;
  }
  const base::DictValue* params = request->FindDict("params");

  if (*method == "initialize") {
    const std::string* version =
        params ? params->FindString("protocolVersion") : nullptr;
    SendResult(
        std::move(reply), id->Clone(),
        base::Value(
            base::DictValue()
                .Set("protocolVersion", version ? *version : kProtocolVersion)
                .Set("capabilities",
                     base::DictValue().Set(
                         "tools", base::DictValue().Set("listChanged", false)))
                .Set("serverInfo", base::DictValue()
                                       .Set("name", "lunar")
                                       .Set("version", "0.1.0"))
                .Set("instructions",
                     "Lunar browser: the user's open tabs, folders and "
                     "bookmarks, for one profile. Only titles, URLs and "
                     "<head> metadata are available, never page content. "
                     "Ask the user before any change: opening, closing, "
                     "moving or changing tabs, folders or bookmarks.")));
    return;
  }
  if (*method == "ping") {
    SendResult(std::move(reply), id->Clone(), base::Value(base::DictValue()));
    return;
  }
  if (*method == "tools/list") {
    SendResult(std::move(reply), id->Clone(),
               base::Value(base::DictValue().Set("tools", ToolDefinitions())));
    return;
  }
  if (*method != "tools/call") {
    SendError(std::move(reply), id->Clone(), -32601,
              "Method not found: " + *method);
    return;
  }

  Profile* profile =
      g_browser_process->profile_manager()->GetProfileByPath(
          profile_dir->second);
  const std::string* name = params ? params->FindString("name") : nullptr;
  if (!profile || !name) {
    SendError(std::move(reply), id->Clone(), -32602,
              !profile ? "This profile isn't open in Lunar."
                       : "Tool name is required.");
    return;
  }
  const base::DictValue* arguments = params->FindDict("arguments");
  const std::string tool = *name;
  CallTool(
      profile, tool, arguments,
      base::BindOnce(
          [](Reply reply, base::Value id, base::FilePath profile_dir,
             std::string tool, std::string arguments, base::Value result,
             bool error) {
            const std::string text = result.is_string()
                                         ? result.GetString()
                                         : base::WriteJson(result).value_or("");
            Audit(profile_dir,
                  tool + " " + arguments + (error ? " -> error" : " -> ok, ") +
                      (error ? std::string()
                             : base::NumberToString(text.size()) + " bytes"));
            SendResult(
                std::move(reply), std::move(id),
                base::Value(
                    base::DictValue()
                        .Set("content", base::ListValue().Append(
                                            base::DictValue()
                                                .Set("type", "text")
                                                .Set("text", text)))
                        .Set("isError", error)));
          },
          std::move(reply), id->Clone(), profile_dir->second, tool,
          arguments ? base::WriteJson(*arguments).value_or("{}") : "{}"));
}

void OnTokensReady(std::map<std::string, base::FilePath> tokens) {
  if (!g_state) {
    return;
  }
  g_state->tokens = std::move(tokens);
  g_state->server = base::SequenceBound<ServerCore>(
      content::GetIOThreadTaskRunner({}),
      base::BindPostTask(content::GetUIThreadTaskRunner({}),
                         base::BindRepeating(&HandleRequest)));
}

// Creates tokens and starts listening; defined below.
void StartWhenIdle();

}  // namespace

base::ListValue BrowserToolDefinitions() {
  return ToolDefinitions();
}

void CallBrowserTool(Profile* profile,
                     const std::string& caller,
                     const std::string& name,
                     const base::DictValue& arguments,
                     BrowserToolCallback callback) {
  CallTool(profile, name, &arguments,
           base::BindOnce(
               [](base::FilePath profile_dir, std::string line,
                  BrowserToolCallback callback, base::Value result,
                  bool error) {
                 Audit(profile_dir, line + (error ? " -> error" : " -> ok"));
                 std::move(callback).Run(std::move(result), error);
               },
               profile->GetPath(),
               caller + ": " + name + " " +
                   base::WriteJson(arguments).value_or("{}"),
               std::move(callback)));
}

void RegisterMcpProfilePrefs(user_prefs::PrefRegistrySyncable* registry) {
  registry->RegisterListPref(kBlockedSitesPref);
  registry->RegisterBooleanPref(kAllowCloudAIPref, false);
}

void StartMcpServer() {
  if (!base::FeatureList::IsEnabled(kLunarMcpServer) || g_state) {
    return;
  }
  g_state = new State();
  // After startup, when the profile manager is set up.
  content::GetUIThreadTaskRunner({base::TaskPriority::BEST_EFFORT})
      ->PostTask(FROM_HERE, base::BindOnce(&StartWhenIdle));
}

void StopMcpServer() {
  delete g_state;
  g_state = nullptr;
}

namespace {

void StartWhenIdle() {
  if (!g_state) {
    return;
  }
  std::vector<base::FilePath> dirs;
  for (const ProfileAttributesEntry* entry :
       g_browser_process->profile_manager()
           ->GetProfileAttributesStorage()
           .GetAllProfilesAttributes()) {
    dirs.push_back(entry->GetPath());
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&EnsureTokens, std::move(dirs)),
      base::BindOnce(&OnTokensReady));
}

}  // namespace

}  // namespace lunar
