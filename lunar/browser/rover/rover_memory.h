// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_ROVER_ROVER_MEMORY_H_
#define BRAVE_LUNAR_BROWSER_ROVER_ROVER_MEMORY_H_

#include <string>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"

namespace base {
class SequencedTaskRunner;
}  // namespace base

namespace lunar {

struct RoverFact {
  std::string id;
  std::string kind;
  std::string text;
  std::string updated;
};

struct RoverTurn {
  std::string user;
  std::string rover;
};

// The kinds of fact Rover keeps.
bool IsFactKind(std::string_view kind);

// What Rover remembers in a profile: the last few exchanges, as plain text
// (no tool output), and a short, capped list of facts about the user. Stored
// as JSON in "<profile>/Rover/rover.json", readable only by the user.
class RoverMemory {
 public:
  explicit RoverMemory(base::FilePath file);
  RoverMemory(const RoverMemory&) = delete;
  RoverMemory& operator=(const RoverMemory&) = delete;
  ~RoverMemory();

  // Runs `done` once the file has been read.
  void WhenLoaded(base::OnceClosure done);

  const std::vector<RoverFact>& facts() const { return facts_; }
  const std::vector<RoverTurn>& history() const { return history_; }

  void AddTurn(std::string user, std::string rover);
  void ClearHistory();
  // Adds a fact, or refreshes the same one. Returns its id.
  std::string Remember(std::string_view kind, std::string_view text);
  bool Forget(std::string_view id);

  base::ListValue FactsJson() const;
  base::ListValue HistoryJson() const;

 private:
  void OnRead(std::string json);
  void Save();

  const base::FilePath file_;
  scoped_refptr<base::SequencedTaskRunner> io_;
  bool loaded_ = false;
  std::vector<base::OnceClosure> waiting_;
  std::vector<RoverFact> facts_;
  std::vector<RoverTurn> history_;
  base::WeakPtrFactory<RoverMemory> weak_factory_{this};
};

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_ROVER_ROVER_MEMORY_H_
