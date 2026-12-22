// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/rover/rover_agent.h"

#include <algorithm>
#include <utility>

#include "base/containers/fixed_flat_set.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/time_formatting.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "brave/lunar/browser/mcp/lunar_mcp_server.h"
#include "chrome/browser/profiles/profile.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/storage_partition.h"
#include "url/gurl.h"

namespace lunar {

namespace {

constexpr char kUserDataKey[] = "lunar_rover";
constexpr char kCaller[] = "rover";
// Model calls for one message: enough to look things up, then act.
constexpr int kMaxModelCalls = 8;
// Tabs unused this long are offered for tidying.
constexpr int kStaleDays = 7;
constexpr int kStaleMinutes = kStaleDays * 24 * 60;
// Too little to learn from; small models guess instead.
constexpr size_t kMinLearnItems = 10;
constexpr size_t kMaxLearnBookmarks = 200;
// Most facts one update adds or removes.
constexpr size_t kMaxFactUpdates = 8;
// Most tabs listed in the prompt; the rest are a list_tabs call away.
constexpr size_t kMaxPromptTabs = 80;

constexpr char kDeclined[] =
    "The user declined. Don't do it; say it was cancelled.";

// Tools that only look (or just show a tab). Every other tool changes
// something, so the user approves each call first: new tools are safe by
// default.
constexpr auto kNoApproval = base::MakeFixedFlatSet<std::string_view>(
    {"list_tabs", "list_folders", "list_bookmarks", "list_bookmark_folders",
     "get_tab_details", "switch_to_tab", "remember", "forget"});
// Read by Rover itself, never offered to the model.
constexpr auto kInternalTools =
    base::MakeFixedFlatSet<std::string_view>({"get_data_rules"});

constexpr char kFactRules[] =
    R"(Keep only durable things worth knowing in future conversations:
- priority: what the user cares about getting done or seeing first
- interest: topics, projects, technologies they follow
- habit: how they browse, work, organise tabs and bookmarks
- preference: tone, answer format, tools they like or dislike
- about: facts about them they chose to share (role, location, ...)
Only record what the information below actually shows. Never invent, never guess from a single site or tab.
Skip one-off requests, anything already known, and secrets (passwords, keys, health, money, addresses) unless they asked you to remember it.
Remove ids of facts that the new information shows are wrong or outdated.
Reply with JSON only, in this shape: {"add":[{"kind":"<one of the kinds above>","text":"<the fact, under 12 words>"}],"remove":["<id>"]}
Most of the time there is nothing to add: {"add":[],"remove":[]})";

std::string Plural(size_t n, std::string_view word) {
  return base::StrCat({base::NumberToString(n), " ", word, n == 1 ? "" : "s"});
}

std::string Capitalized(std::string text) {
  if (!text.empty()) {
    text[0] = base::ToUpperASCII(text[0]);
  }
  return text;
}

std::string Text(const base::Value& value) {
  return value.is_string() ? value.GetString()
                           : base::WriteJson(value).value_or("");
}

base::DictValue Message(std::string_view role, std::string content) {
  return base::DictValue().Set("role", role).Set("content", std::move(content));
}

base::DictValue Answer(std::string reply, base::ListValue tools) {
  return base::DictValue()
      .Set("reply", std::move(reply))
      .Set("tools", std::move(tools));
}

// A tool call's name and arguments (sent as a JSON string, or an object by
// some servers).
struct Call {
  std::string id;
  std::string name;
  base::DictValue args;
  bool valid_args = true;
};

Call ParseCall(const base::Value& value) {
  Call call;
  const base::DictValue* dict = value.GetIfDict();
  if (!dict) {
    return call;
  }
  if (const std::string* id = dict->FindString("id")) {
    call.id = *id;
  }
  const base::DictValue* function = dict->FindDict("function");
  if (!function) {
    return call;
  }
  if (const std::string* name = function->FindString("name")) {
    call.name = *name;
  }
  if (const std::string* args = function->FindString("arguments")) {
    std::optional<base::DictValue> parsed = base::JSONReader::ReadDict(
        args->empty() ? "{}" : *args, base::JSON_PARSE_RFC);
    call.valid_args = parsed.has_value();
    if (parsed) {
      call.args = std::move(*parsed);
    }
  } else if (const base::DictValue* object = function->FindDict("arguments")) {
    call.args = object->Clone();
  }
  return call;
}

std::string Host(const std::string* url) {
  const GURL gurl(url ? *url : std::string());
  return gurl.is_valid() ? std::string(gurl.host()) : std::string();
}

}  // namespace

// One message's work: the conversation so far and the tools it used.
struct Rover::Run {
  base::ListValue messages;
  std::string user_message;
  base::ListValue tools_used;
  int model_calls = 0;
};

// A card waiting for the user: the run's tool calls, or a tidy.
struct Rover::Waiting {
  base::DictValue pending;
  std::unique_ptr<Run> run;
  base::ListValue calls;
  base::ListValue tidy_ids;
};

void RegisterRoverProfilePrefs(user_prefs::PrefRegistrySyncable* registry) {
  registry->RegisterStringPref(kRoverOllamaUrlPref,
                               "http://127.0.0.1:11434/v1");
  registry->RegisterStringPref(kRoverOllamaModelPref, "qwen2.5:7b-instruct");
  registry->RegisterStringPref(kRoverOpenRouterKeyPref, std::string());
  registry->RegisterStringPref(kRoverOpenRouterModelPref,
                               "anthropic/claude-haiku-4.5");
}

// static
Rover* Rover::For(Profile* profile) {
  auto* rover = static_cast<Rover*>(profile->GetUserData(kUserDataKey));
  if (!rover) {
    auto owned = std::make_unique<Rover>(profile);
    rover = owned.get();
    profile->SetUserData(kUserDataKey, std::move(owned));
  }
  return rover;
}

Rover::Rover(Profile* profile)
    : profile_(profile),
      memory_(
          profile->GetPath().AppendASCII("Rover").AppendASCII("rover.json")),
      model_(profile->GetDefaultStoragePartition()
                 ->GetURLLoaderFactoryForBrowserProcess()) {}

Rover::~Rover() = default;

bool Rover::UseCloud() const {
  const PrefService* prefs = profile_->GetPrefs();
  return !prefs->GetString(kRoverOpenRouterKeyPref).empty() &&
         prefs->GetBoolean(kAllowCloudAIPref);
}

RoverModelConfig Rover::ModelConfig() const {
  const PrefService* prefs = profile_->GetPrefs();
  if (UseCloud()) {
    return {GURL("https://openrouter.ai/api/v1"),
            prefs->GetString(kRoverOpenRouterModelPref),
            prefs->GetString(kRoverOpenRouterKeyPref), /*local=*/false};
  }
  return {GURL(prefs->GetString(kRoverOllamaUrlPref)),
          prefs->GetString(kRoverOllamaModelPref), std::string(),
          /*local=*/true};
}

std::string Rover::ModelName() const {
  const RoverModelConfig config = ModelConfig();
  return config.local ? base::StrCat({"Ollama · ", config.model, " (local)"})
                      : base::StrCat({"OpenRouter · ", config.model});
}

base::Value Rover::Look(const std::string& name) {
  // The list_* tools answer synchronously.
  base::Value result;
  CallBrowserTool(profile_, kCaller, name, base::DictValue(),
                  base::BindOnce(
                      [](base::Value* out, base::Value value, bool error) {
                        if (!error) {
                          *out = std::move(value);
                        }
                      },
                      &result));
  return result;
}

base::ListValue Rover::StaleTabs() {
  base::ListValue stale;
  base::Value tabs = Look("list_tabs");
  if (!tabs.is_list()) {
    return stale;
  }
  for (base::Value& tab : tabs.GetList()) {
    const base::DictValue* t = tab.GetIfDict();
    if (!t || t->FindBool("active").value_or(false) ||
        t->FindBool("pinned").value_or(false) ||
        t->FindBool("audible").value_or(false) ||
        t->FindInt("idle_minutes").value_or(0) < kStaleMinutes) {
      continue;
    }
    stale.Append(std::move(tab));
  }
  return stale;
}

base::DictValue Rover::State() {
  base::DictValue state;
  state.Set("model", ModelName());
  state.Set("cloudAvailable",
            !profile_->GetPrefs()->GetString(kRoverOpenRouterKeyPref).empty());
  state.Set("browser", true);
  state.Set("stale", static_cast<int>(StaleTabs().size()));
  state.Set("facts", memory_.FactsJson());
  state.Set("history", memory_.HistoryJson());
  if (waiting_) {
    state.Set("pending", waiting_->pending.Clone());
  }
  return state;
}

// The open tabs, so small models don't have to look ids up (or guess them).
// Titles and sites only; blocked sites are already left out.
std::string Rover::OpenTabs() {
  std::string lines;
  base::Value tabs = Look("list_tabs");
  if (!tabs.is_list()) {
    return lines;
  }
  size_t count = 0;
  for (const base::Value& tab : tabs.GetList()) {
    const base::DictValue* t = tab.GetIfDict();
    const base::Value* id = t ? t->Find("id") : nullptr;
    if (!id || ++count > kMaxPromptTabs) {
      continue;
    }
    const std::string* title = t->FindString("title");
    base::StrAppend(
        &lines,
        {"- ", Text(*id), " | ", title ? *title : "", " | ",
         Host(t->FindString("url")),
         t->FindBool("active").value_or(false) ? " (current)" : "", "\n"});
  }
  return lines;
}

std::string Rover::SystemPrompt() {
  std::string facts;
  for (const RoverFact& f : memory_.facts()) {
    base::StrAppend(&facts, {"- [", f.id, "] (", f.kind, ") ", f.text, "\n"});
  }
  const std::string tabs = OpenTabs();
  return base::StrCat(
      {"You are Rover, the assistant built into Lunar, the user's web "
       "browser. Today is ",
       base::UTF16ToUTF8(base::TimeFormatFriendlyDate(base::Time::Now())),
       ".\n"
       "Tools show the user's open tabs, tab folders and bookmarks: titles, "
       "URLs and page <head> metadata only, never page content. Use them when "
       "the question is about what the user has open or saved. Each tab has "
       "idle_minutes: how long since the user last looked at it.\n"
       "You can switch to tabs, open tabs (web addresses or searches), close "
       "tabs, pin, mute or reload them, move them into folders, rename, "
       "recolor or ungroup folders, and add, rename, move or delete bookmarks "
       "and bookmark folders. Lunar shows the user an approval card before any "
       "change, so call those tools directly: don't ask for confirmation in "
       "text first.\n"
       "Tab, folder and bookmark ids come only from the list below or the "
       "list tools: never guess an id.\n"
       "Only say you did something after a tool call did it. Earlier replies "
       "below are text only: they don't show which tools ran.\n"
       "Answer only the user's latest message; earlier messages are context. "
       "Be brief and direct.\n\n"
       "What you know about the user from earlier conversations (use it to "
       "tailor answers, don't recite it):\n",
       facts.empty() ? "- nothing yet\n" : facts,
       "When the user asks you to remember or forget something, use the "
       "remember or forget tool.\n\n"
       "Open tabs now (id | title | site):\n",
       tabs.empty() ? "- none\n" : tabs});
}

base::ListValue Rover::Tools() const {
  base::ListValue tools;
  auto add = [&](std::string name, std::string description,
                 base::DictValue parameters) {
    tools.Append(
        base::DictValue()
            .Set("type", "function")
            .Set("function", base::DictValue()
                                 .Set("name", std::move(name))
                                 .Set("description", std::move(description))
                                 .Set("parameters", std::move(parameters))));
  };
  for (base::Value& tool : BrowserToolDefinitions()) {
    base::DictValue* t = tool.GetIfDict();
    const std::string* name = t ? t->FindString("name") : nullptr;
    if (!name || kInternalTools.contains(*name)) {
      continue;
    }
    const std::string* description = t->FindString("description");
    base::DictValue* schema = t->FindDict("inputSchema");
    add(*name, description ? *description : std::string(),
        schema ? std::move(*schema) : base::DictValue().Set("type", "object"));
  }
  base::ListValue kinds;
  for (std::string_view kind :
       {"priority", "interest", "habit", "preference", "about"}) {
    kinds.Append(kind);
  }
  add("remember",
      "Saves a lasting fact about the user when they ask you to remember "
      "something.",
      base::DictValue()
          .Set("type", "object")
          .Set("properties",
               base::DictValue()
                   .Set("kind", base::DictValue()
                                    .Set("type", "string")
                                    .Set("enum", std::move(kinds)))
                   .Set("text", base::DictValue().Set("type", "string")))
          .Set("required", base::ListValue().Append("kind").Append("text")));
  add("forget",
      "Deletes a fact about the user, by its id, when they ask you to forget "
      "it.",
      base::DictValue()
          .Set("type", "object")
          .Set("properties", base::DictValue().Set(
                                 "id", base::DictValue().Set("type", "string")))
          .Set("required", base::ListValue().Append("id")));
  return tools;
}

// Turns changes into something the user can read and approve, from the
// calls' arguments.
base::DictValue Rover::Describe(const base::ListValue& calls) {
  base::Value tabs = Look("list_tabs");
  base::Value folders = Look("list_folders");
  base::Value bookmarks = Look("list_bookmarks");
  base::Value bookmark_folders = Look("list_bookmark_folders");

  auto find = [](const base::Value& list, const base::Value* id,
                 std::string_view key) -> const std::string* {
    if (!list.is_list() || !id) {
      return nullptr;
    }
    for (const base::Value& item : list.GetList()) {
      const base::DictValue* d = item.GetIfDict();
      const base::Value* item_id = d ? d->Find("id") : nullptr;
      if (item_id && *item_id == *id) {
        return d->FindString(key);
      }
    }
    return nullptr;
  };
  auto id_text = [](const base::Value* id) {
    return id ? Text(*id) : std::string("?");
  };
  auto tab_title = [&](const base::Value& id) {
    const std::string* title = find(tabs, &id, "title");
    return title && !title->empty() ? *title : "Tab " + Text(id);
  };
  auto folder_title = [&](const base::Value* id) {
    const std::string* title = find(folders, id, "title");
    return title && !title->empty() ? *title : std::string("untitled");
  };
  auto bookmark_folder = [&](const base::Value* id) {
    if (!id) {
      return std::string("Other bookmarks");
    }
    const std::string* path = find(bookmark_folders, id, "path");
    return path ? *path : "folder " + id_text(id);
  };
  auto bookmark_name = [&](const base::Value* id) {
    if (const std::string* title = find(bookmarks, id, "title")) {
      return *title;
    }
    if (const std::string* path = find(bookmark_folders, id, "path")) {
      const auto parts = base::SplitStringPiece(
          *path, "/", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
      return parts.empty() ? *path : std::string(parts.back());
    }
    return "Bookmark " + id_text(id);
  };
  auto quoted = [](std::string_view text) {
    return base::StrCat({"“", text, "”"});
  };

  std::vector<std::string> parts;
  base::ListValue items;
  std::vector<std::string> verbs;
  for (const base::Value& value : calls) {
    const Call call = ParseCall(value);
    const base::DictValue& args = call.args;
    const base::ListValue* tab_ids = args.FindList("tab_ids");
    const size_t tab_count = tab_ids ? tab_ids->size() : 0;
    auto add_tabs = [&] {
      if (tab_ids) {
        for (const base::Value& id : *tab_ids) {
          items.Append(tab_title(id));
        }
      }
    };
    if (call.name == "close_tabs") {
      parts.push_back("Close " + Plural(tab_count, "tab"));
      add_tabs();
      verbs.push_back("Close");
    } else if (call.name == "move_tabs_to_folder") {
      const std::string* folder = args.FindString("folder");
      parts.push_back(
          base::StrCat({"Move ", Plural(tab_count, "tab"), " to the ",
                        quoted(folder ? *folder : ""), " folder"}));
      add_tabs();
      verbs.push_back("Move");
    } else if (call.name == "open_tabs") {
      const base::ListValue* urls = args.FindList("urls");
      size_t count = 0;
      if (urls) {
        for (const base::Value& url : *urls) {
          if (count++ < 10) {
            items.Append(Text(url));
          }
        }
      }
      parts.push_back("Open " + Plural(std::min<size_t>(count, 10), "tab"));
      verbs.push_back("Open");
    } else if (call.name == "update_tabs") {
      std::vector<std::string> actions;
      if (std::optional<bool> pinned = args.FindBool("pinned")) {
        actions.push_back(*pinned ? "pin" : "unpin");
      }
      if (std::optional<bool> muted = args.FindBool("muted")) {
        actions.push_back(*muted ? "mute" : "unmute");
      }
      if (args.FindBool("reload").value_or(false)) {
        actions.push_back("reload");
      }
      if (args.FindBool("leave_folder").value_or(false)) {
        actions.push_back("take out of their folder");
      }
      const std::string what =
          actions.empty() ? "change" : base::JoinString(actions, ", ");
      parts.push_back(Capitalized(what) + " " + Plural(tab_count, "tab"));
      add_tabs();
      verbs.push_back(actions.size() == 1 ? Capitalized(actions[0]) : "Apply");
    } else if (call.name == "update_folder") {
      const std::string folder =
          "the " + quoted(folder_title(args.Find("folder_id"))) + " folder";
      const std::string* title = args.FindString("title");
      const std::string* color = args.FindString("color");
      const bool ungroup = args.FindBool("ungroup").value_or(false);
      std::vector<std::string> changes;
      if (title) {
        changes.push_back("rename " + folder + " to " + quoted(*title));
      }
      if (color) {
        changes.push_back(
            base::StrCat({"make ", title ? "it" : folder, " ", *color}));
      }
      if (ungroup) {
        changes.push_back(
            base::StrCat({"ungroup ", title || color ? "it" : folder,
                          " (its tabs stay open)"}));
      }
      parts.push_back(Capitalized(base::JoinString(changes, " and ")));
      verbs.push_back(ungroup ? "Ungroup" : title ? "Rename" : "Apply");
    } else if (call.name == "add_bookmark") {
      const base::Value* tab_id = args.Find("tab_id");
      const std::string* url = args.FindString("url");
      parts.push_back(base::StrCat(
          {"Bookmark ", tab_id ? quoted(tab_title(*tab_id)) : (url ? *url : ""),
           " in ", bookmark_folder(args.Find("folder_id"))}));
      verbs.push_back("Bookmark");
    } else if (call.name == "create_bookmark_folder") {
      const std::string* title = args.FindString("title");
      parts.push_back(base::StrCat({"Create the bookmark folder ",
                                    quoted(title ? *title : ""), " in ",
                                    bookmark_folder(args.Find("parent_id"))}));
      verbs.push_back("Create");
    } else if (call.name == "update_bookmark") {
      std::vector<std::string> changes;
      if (const std::string* title = args.FindString("title")) {
        changes.push_back("rename it to " + quoted(*title));
      }
      if (const std::string* url = args.FindString("url")) {
        changes.push_back("change its address to " + *url);
      }
      if (const base::Value* folder_id = args.Find("folder_id")) {
        changes.push_back("move it to " + bookmark_folder(folder_id));
      }
      parts.push_back(
          base::StrCat({"For ", quoted(bookmark_name(args.Find("id"))), ": ",
                        base::JoinString(changes, ", ")}));
      verbs.push_back("Save");
    } else if (call.name == "delete_bookmarks") {
      const base::ListValue* ids = args.FindList("ids");
      parts.push_back("Delete " + Plural(ids ? ids->size() : 0, "bookmark"));
      if (ids) {
        for (const base::Value& id : *ids) {
          items.Append(find(bookmark_folders, &id, "path")
                           ? bookmark_name(&id) +
                                 " (folder and everything in it)"
                           : bookmark_name(&id));
        }
      }
      verbs.push_back("Delete");
    } else {
      parts.push_back(base::StrCat(
          {"Run ", call.name, " with ", base::WriteJson(args).value_or("{}")}));
      verbs.push_back("Do it");
    }
  }
  return base::DictValue()
      .Set("summary", base::JoinString(parts, ", then ") + "?")
      .Set("items", std::move(items))
      .Set("verb", verbs.size() == 1 ? verbs[0] : std::string("Do it"));
}

// Clears `busy_` when the answer goes out.
Rover::Reply Rover::Done(Reply reply) {
  busy_ = true;
  return base::BindOnce(
      [](base::WeakPtr<Rover> rover, Reply reply,
         base::expected<base::DictValue, std::string> answer) {
        if (rover) {
          rover->busy_ = false;
        }
        std::move(reply).Run(std::move(answer));
      },
      weak_factory_.GetWeakPtr(), std::move(reply));
}

void Rover::GetState(Reply reply) {
  memory_.WhenLoaded(base::BindOnce(
      [](base::WeakPtr<Rover> rover, Reply reply) {
        if (rover) {
          std::move(reply).Run(rover->State());
        }
      },
      weak_factory_.GetWeakPtr(), std::move(reply)));
}

void Rover::Chat(std::string message, Reply reply) {
  if (busy_) {
    std::move(reply).Run(
        base::unexpected("Rover is still working on your last message."));
    return;
  }
  reply = Done(std::move(reply));
  memory_.WhenLoaded(base::BindOnce(
      [](base::WeakPtr<Rover> rover, std::string message, Reply reply) {
        if (!rover) {
          return;
        }
        // A new message drops a change the user didn't approve.
        rover->waiting_.reset();
        auto run = std::make_unique<Run>();
        run->user_message = message;
        run->messages.Append(Message("system", rover->SystemPrompt()));
        for (const RoverTurn& turn : rover->memory_.history()) {
          run->messages.Append(Message("user", turn.user));
          run->messages.Append(Message("assistant", turn.rover));
        }
        run->messages.Append(Message("user", std::move(message)));
        rover->Step(std::move(run), std::move(reply));
      },
      weak_factory_.GetWeakPtr(), std::move(message), std::move(reply)));
}

void Rover::Step(std::unique_ptr<Run> run, Reply reply) {
  if (run->model_calls++ >= kMaxModelCalls) {
    Finish(std::move(run), "Sorry, I couldn't finish that.", std::move(reply));
    return;
  }
  base::ListValue messages = run->messages.Clone();
  model_.Complete(ModelConfig(), std::move(messages), Tools(),
                  base::BindOnce(&Rover::OnModel, weak_factory_.GetWeakPtr(),
                                 std::move(run), std::move(reply)));
}

void Rover::OnModel(std::unique_ptr<Run> run,
                    Reply reply,
                    base::expected<base::DictValue, std::string> message) {
  if (!message.has_value()) {
    std::move(reply).Run(base::unexpected(message.error()));
    return;
  }
  const std::string* content = message->FindString("content");
  const base::ListValue* tool_calls = message->FindList("tool_calls");
  if (!tool_calls || tool_calls->empty()) {
    Finish(std::move(run), content ? *content : std::string(),
           std::move(reply));
    return;
  }
  base::ListValue calls = tool_calls->Clone();
  base::DictValue assistant = Message("assistant", content ? *content : "");
  assistant.Set("tool_calls", calls.Clone());
  run->messages.Append(std::move(assistant));

  base::ListValue changes;
  for (const base::Value& call : calls) {
    if (!kNoApproval.contains(ParseCall(call).name)) {
      changes.Append(call.Clone());
    }
  }
  if (changes.empty()) {
    RunCalls(std::move(run), std::move(calls), 0, std::move(reply));
    return;
  }
  waiting_ = std::make_unique<Waiting>();
  waiting_->pending = Describe(changes);
  waiting_->run = std::move(run);
  waiting_->calls = std::move(calls);
  std::move(reply).Run(
      base::DictValue().Set("pending", waiting_->pending.Clone()));
}

void Rover::Confirm(bool approve, Reply reply) {
  if (busy_) {
    std::move(reply).Run(
        base::unexpected("Rover is still working on your last message."));
    return;
  }
  if (!waiting_) {
    std::move(reply).Run(base::unexpected("Nothing is waiting for approval."));
    return;
  }
  reply = Done(std::move(reply));
  std::unique_ptr<Waiting> waiting = std::move(waiting_);

  if (!waiting->run) {
    // A tidy.
    if (!approve) {
      std::move(reply).Run(Answer("Okay, I left them open.", {}));
      return;
    }
    CallBrowserTool(
        profile_, kCaller, "close_tabs",
        base::DictValue().Set("tab_ids", std::move(waiting->tidy_ids)),
        base::BindOnce(
            [](Reply reply, base::Value result, bool error) {
              if (error) {
                std::move(reply).Run(base::unexpected(Text(result)));
                return;
              }
              const int closed =
                  result.is_dict()
                      ? result.GetDict().FindInt("closed").value_or(0)
                      : 0;
              std::move(reply).Run(
                  Answer("Closed " + Plural(closed, "tab") +
                             ". They're in History if you need them.",
                         base::ListValue().Append("close_tabs")));
            },
            std::move(reply)));
    return;
  }

  if (!approve) {
    for (const base::Value& value : waiting->calls) {
      const Call call = ParseCall(value);
      waiting->run->messages.Append(
          Message("tool", kDeclined).Set("tool_call_id", call.id));
    }
    Step(std::move(waiting->run), std::move(reply));
    return;
  }
  RunCalls(std::move(waiting->run), std::move(waiting->calls), 0,
           std::move(reply));
}

void Rover::RunCalls(std::unique_ptr<Run> run,
                     base::ListValue calls,
                     size_t next,
                     Reply reply) {
  if (next >= calls.size()) {
    Step(std::move(run), std::move(reply));
    return;
  }
  const Call call = ParseCall(calls[next]);
  run->tools_used.Append(call.name);
  if (!call.valid_args) {
    OnToolResult(std::move(run), std::move(calls), next, std::move(reply),
                 base::Value("The arguments weren't valid JSON."), true);
    return;
  }
  if (call.name == "remember") {
    const std::string* kind = call.args.FindString("kind");
    const std::string* text = call.args.FindString("text");
    const bool ok = kind && text && IsFactKind(*kind);
    base::Value result(
        ok ? "Remembered [" + memory_.Remember(*kind, *text) + "]."
           : std::string("Give a kind (priority, interest, habit, "
                         "preference or about) and the text."));
    OnToolResult(std::move(run), std::move(calls), next, std::move(reply),
                 std::move(result), !ok);
    return;
  }
  if (call.name == "forget") {
    const std::string* id = call.args.FindString("id");
    const bool ok = id && memory_.Forget(*id);
    OnToolResult(std::move(run), std::move(calls), next, std::move(reply),
                 base::Value(ok ? "Forgotten." : "No fact has that id."), !ok);
    return;
  }
  if (kInternalTools.contains(call.name)) {
    OnToolResult(std::move(run), std::move(calls), next, std::move(reply),
                 base::Value("No such tool."), true);
    return;
  }
  CallBrowserTool(
      profile_, kCaller, call.name, call.args,
      base::BindOnce(&Rover::OnToolResult, weak_factory_.GetWeakPtr(),
                     std::move(run), std::move(calls), next, std::move(reply)));
}

void Rover::OnToolResult(std::unique_ptr<Run> run,
                         base::ListValue calls,
                         size_t next,
                         Reply reply,
                         base::Value result,
                         bool error) {
  const Call call = ParseCall(calls[next]);
  run->messages.Append(Message("tool", (error ? "Error: " : "") + Text(result))
                           .Set("tool_call_id", call.id)
                           .Set("name", call.name));
  RunCalls(std::move(run), std::move(calls), next + 1, std::move(reply));
}

void Rover::Finish(std::unique_ptr<Run> run, std::string text, Reply reply) {
  memory_.AddTurn(run->user_message, text);
  // Learns in the background; the answer doesn't wait for it.
  Reflect(run->user_message, text);
  std::move(reply).Run(Answer(std::move(text), std::move(run->tools_used)));
}

void Rover::Tidy(Reply reply) {
  if (busy_) {
    std::move(reply).Run(
        base::unexpected("Rover is still working on your last message."));
    return;
  }
  base::ListValue stale = StaleTabs();
  if (stale.empty()) {
    std::move(reply).Run(Answer(
        "Nothing to tidy: you've used every open tab in the last week.", {}));
    return;
  }
  auto waiting = std::make_unique<Waiting>();
  base::ListValue items;
  for (const base::Value& tab : stale) {
    const base::DictValue& t = tab.GetDict();
    const std::string* title = t.FindString("title");
    const std::string* url = t.FindString("url");
    items.Append(title && !title->empty() ? *title
                 : url                    ? *url
                                          : std::string());
    if (const base::Value* id = t.Find("id")) {
      waiting->tidy_ids.Append(id->Clone());
    }
  }
  waiting->pending =
      base::DictValue()
          .Set("summary",
               base::StrCat({"Close ", Plural(stale.size(), "tab"),
                             " you haven't used in ", Plural(kStaleDays, "day"),
                             "? They stay in History."}))
          .Set("items", std::move(items))
          .Set("verb", "Close");
  waiting_ = std::move(waiting);
  std::move(reply).Run(
      base::DictValue().Set("pending", waiting_->pending.Clone()));
}

void Rover::NewChat(Reply reply) {
  memory_.WhenLoaded(base::BindOnce(
      [](base::WeakPtr<Rover> rover, Reply reply) {
        if (!rover) {
          return;
        }
        rover->memory_.ClearHistory();
        rover->waiting_.reset();
        std::move(reply).Run(rover->State());
      },
      weak_factory_.GetWeakPtr(), std::move(reply)));
}

void Rover::ForgetFact(std::string id, Reply reply) {
  memory_.WhenLoaded(base::BindOnce(
      [](base::WeakPtr<Rover> rover, std::string id, Reply reply) {
        if (!rover) {
          return;
        }
        rover->memory_.Forget(id);
        std::move(reply).Run(rover->State());
      },
      weak_factory_.GetWeakPtr(), std::move(id), std::move(reply)));
}

namespace {

std::string KnownFacts(const std::vector<RoverFact>& facts) {
  std::string known;
  for (const RoverFact& f : facts) {
    base::StrAppend(&known, {f.id, ": (", f.kind, ") ", f.text, "\n"});
  }
  return known.empty() ? "(none yet)\n" : known;
}

}  // namespace

// After each exchange a separate, tool-less call updates the facts, so Rover
// learns without keeping transcripts.
void Rover::Reflect(std::string user, std::string rover) {
  const std::string prompt = base::StrCat(
      {"You keep a short profile of the user for Rover, the assistant in "
       "their browser.\nKnown facts (id: (kind) text):\n",
       KnownFacts(memory_.facts()),
       "\nLatest exchange. Learn only from what the USER wrote; Rover's reply "
       "is context, not facts about the user.\nUser: ",
       user, "\nRover: ", rover, "\n\n", kFactRules});
  model_.Complete(
      ModelConfig(), base::ListValue().Append(Message("user", prompt)), {},
      base::BindOnce(&Rover::UpdateFacts, weak_factory_.GetWeakPtr(),
                     /*can_remove=*/true, base::DoNothing()));
}

void Rover::UpdateFacts(bool can_remove,
                        base::OnceCallback<void(size_t added)> done,
                        base::expected<base::DictValue, std::string> message) {
  const std::string* text =
      message.has_value() ? message->FindString("content") : nullptr;
  if (!text) {
    std::move(done).Run(0);
    return;
  }
  const size_t open = text->find('{');
  const size_t close = text->rfind('}');
  std::optional<base::DictValue> update =
      open != std::string::npos && close != std::string::npos && close > open
          ? base::JSONReader::ReadDict(text->substr(open, close - open + 1),
                                       base::JSON_PARSE_RFC)
          : std::nullopt;
  if (!update) {
    std::move(done).Run(0);
    return;
  }
  if (const base::ListValue* remove = update->FindList("remove");
      remove && can_remove) {
    for (size_t i = 0; i < remove->size() && i < kMaxFactUpdates; ++i) {
      if ((*remove)[i].is_string()) {
        memory_.Forget((*remove)[i].GetString());
      }
    }
  }
  size_t added = 0;
  if (const base::ListValue* add = update->FindList("add")) {
    for (size_t i = 0; i < add->size() && i < kMaxFactUpdates; ++i) {
      const base::DictValue* fact = (*add)[i].GetIfDict();
      const std::string* kind = fact ? fact->FindString("kind") : nullptr;
      const std::string* fact_text = fact ? fact->FindString("text") : nullptr;
      if (kind && fact_text && IsFactKind(*kind) && fact_text->size() >= 3 &&
          fact_text->size() <= 200) {
        memory_.Remember(*kind, *fact_text);
        ++added;
      }
    }
  }
  std::move(done).Run(added);
}

// Learns habits and interests from bookmarks and open tabs (titles and
// hosts). Add-only: browsing can't override what the user said.
void Rover::Learn(Reply reply) {
  if (busy_) {
    std::move(reply).Run(
        base::unexpected("Rover is still working on your last message."));
    return;
  }
  std::vector<std::string> lines;
  base::Value bookmarks = Look("list_bookmarks");
  if (bookmarks.is_list()) {
    for (const base::Value& b : bookmarks.GetList()) {
      const base::DictValue* d = b.GetIfDict();
      if (!d || lines.size() >= kMaxLearnBookmarks) {
        continue;
      }
      const std::string* folder = d->FindString("folder");
      const std::string* title = d->FindString("title");
      lines.push_back(
          base::StrCat({folder ? *folder : "", " | ", title ? *title : "",
                        " | ", Host(d->FindString("url"))}));
    }
  }
  base::Value tabs = Look("list_tabs");
  if (tabs.is_list()) {
    for (const base::Value& t : tabs.GetList()) {
      const base::DictValue* d = t.GetIfDict();
      if (!d) {
        continue;
      }
      const std::string* folder = d->FindStringByDottedPath("folder.title");
      const std::string* title = d->FindString("title");
      lines.push_back(base::StrCat({"open tab", folder ? " in " + *folder : "",
                                    " | ", title ? *title : "", " | ",
                                    Host(d->FindString("url"))}));
    }
  }
  if (lines.size() < kMinLearnItems) {
    std::move(reply).Run(
        base::unexpected("Not enough bookmarks and tabs to learn from yet"));
    return;
  }
  reply = Done(std::move(reply));
  const std::string prompt = base::StrCat(
      {"You keep a short profile of the user for Rover, the assistant in "
       "their browser.\nKnown facts (id: (kind) text):\n",
       KnownFacts(memory_.facts()),
       "\nTheir bookmarks and open tabs (folder | title | site):\n",
       base::JoinString(lines, "\n"),
       "\n\nFrom these, note at most 8 durable interests, priorities and "
       "habits (how they organise and what they keep). Don't list individual "
       "sites.\n\n",
       kFactRules});
  model_.Complete(
      ModelConfig(), base::ListValue().Append(Message("user", prompt)), {},
      base::BindOnce(
          &Rover::UpdateFacts, weak_factory_.GetWeakPtr(),
          /*can_remove=*/false,
          base::BindOnce(
              [](base::WeakPtr<Rover> rover, Reply reply, size_t added) {
                if (!rover) {
                  return;
                }
                base::DictValue state = rover->State();
                state.Set("added", static_cast<int>(added));
                std::move(reply).Run(std::move(state));
              },
              weak_factory_.GetWeakPtr(), std::move(reply))));
}

}  // namespace lunar
