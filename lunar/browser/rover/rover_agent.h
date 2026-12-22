// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_ROVER_ROVER_AGENT_H_
#define BRAVE_LUNAR_BROWSER_ROVER_ROVER_AGENT_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/supports_user_data.h"
#include "base/types/expected.h"
#include "base/values.h"
#include "brave/lunar/browser/rover/rover_memory.h"
#include "brave/lunar/browser/rover/rover_model.h"

class Profile;

namespace user_prefs {
class PrefRegistrySyncable;
}  // namespace user_prefs

namespace lunar {

inline constexpr char kRoverOllamaUrlPref[] = "lunar.rover.ollama_url";
inline constexpr char kRoverOllamaModelPref[] = "lunar.rover.ollama_model";
inline constexpr char kRoverOpenRouterKeyPref[] = "lunar.rover.openrouter_key";
inline constexpr char kRoverOpenRouterModelPref[] =
    "lunar.rover.openrouter_model";

void RegisterRoverProfilePrefs(user_prefs::PrefRegistrySyncable* registry);

// Rover, the assistant in Lunar's side panel: a chat model with the browser's
// tools (lunar_mcp_server.h), run in-process, and a memory per profile.
//
//   message -> model <-> tools -> reply
//
// Anything that changes tabs, folders or bookmarks waits for the user to
// approve a card first, described from the call's arguments, not from what
// the model says it will do.
class Rover : public base::SupportsUserData::Data {
 public:
  // An answer: {reply, tools} or {pending: {summary, items, verb}}, or an
  // error message.
  using Reply =
      base::OnceCallback<void(base::expected<base::DictValue, std::string>)>;

  static Rover* For(Profile* profile);

  explicit Rover(Profile* profile);
  Rover(const Rover&) = delete;
  Rover& operator=(const Rover&) = delete;
  ~Rover() override;

  // What the panel shows: model, facts, history, a pending card...
  void GetState(Reply reply);
  void Chat(std::string message, Reply reply);
  // The user's answer to the pending card.
  void Confirm(bool approve, Reply reply);
  // Offers to close tabs unused for a week.
  void Tidy(Reply reply);
  // Learns interests and habits from bookmark and tab titles.
  void Learn(Reply reply);
  // Forgets the recent exchanges (facts stay).
  void NewChat(Reply reply);
  void ForgetFact(std::string id, Reply reply);

 private:
  struct Run;
  struct Waiting;

  bool UseCloud() const;
  RoverModelConfig ModelConfig() const;
  std::string ModelName() const;
  base::DictValue State();
  std::string OpenTabs();
  std::string SystemPrompt();
  base::ListValue Tools() const;
  // Runs a browser tool that answers at once (the list_* tools).
  base::Value Look(const std::string& name);
  base::ListValue StaleTabs();
  base::DictValue Describe(const base::ListValue& calls);

  // The agent loop.
  void Step(std::unique_ptr<Run> run, Reply reply);
  void OnModel(std::unique_ptr<Run> run,
               Reply reply,
               base::expected<base::DictValue, std::string> message);
  void RunCalls(std::unique_ptr<Run> run,
                base::ListValue calls,
                size_t next,
                Reply reply);
  void OnToolResult(std::unique_ptr<Run> run,
                    base::ListValue calls,
                    size_t next,
                    Reply reply,
                    base::Value result,
                    bool error);
  void Finish(std::unique_ptr<Run> run, std::string text, Reply reply);
  void Reflect(std::string user, std::string rover);
  void UpdateFacts(bool can_remove,
                   base::OnceCallback<void(size_t added)> done,
                   base::expected<base::DictValue, std::string> message);
  Reply Done(Reply reply);

  raw_ptr<Profile> profile_;
  RoverMemory memory_;
  RoverModel model_;
  // A message, card or tidy is being worked on.
  bool busy_ = false;
  std::unique_ptr<Waiting> waiting_;
  base::WeakPtrFactory<Rover> weak_factory_{this};
};

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_ROVER_ROVER_AGENT_H_
