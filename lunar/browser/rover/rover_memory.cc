// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/rover/rover_memory.h"

#include <algorithm>
#include <utility>

#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/i18n/time_formatting.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/rand_util.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "build/build_config.h"

namespace lunar {

namespace {

constexpr std::string_view kFactKinds[] = {"priority", "interest", "habit",
                                           "preference", "about"};
// Exchanges kept and sent with each message.
constexpr size_t kHistoryTurns = 6;
// Most facts kept.
constexpr size_t kMaxFacts = 40;

std::string Now() {
  return base::TimeFormatAsIso8601(base::Time::Now());
}

std::string ReadFile(base::FilePath file) {
  std::string json;
  base::ReadFileToStringWithMaxSize(file, &json, 1024 * 1024);
  return json;
}

void WriteFile(base::FilePath file, std::string json) {
  if (!base::CreateDirectory(file.DirName())) {
    return;
  }
#if BUILDFLAG(IS_POSIX)
  base::SetPosixFilePermissions(file.DirName(), 0700);
#endif
  if (base::ImportantFileWriter::WriteFileAtomically(file, json)) {
#if BUILDFLAG(IS_POSIX)
    base::SetPosixFilePermissions(file, 0600);
#endif
  }
}

}  // namespace

bool IsFactKind(std::string_view kind) {
  return std::ranges::find(kFactKinds, kind) != std::end(kFactKinds);
}

RoverMemory::RoverMemory(base::FilePath file)
    : file_(std::move(file)),
      io_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
           base::TaskShutdownBehavior::BLOCK_SHUTDOWN})) {
  io_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&ReadFile, file_),
      base::BindOnce(&RoverMemory::OnRead, weak_factory_.GetWeakPtr()));
}

RoverMemory::~RoverMemory() = default;

void RoverMemory::WhenLoaded(base::OnceClosure done) {
  if (loaded_) {
    std::move(done).Run();
  } else {
    waiting_.push_back(std::move(done));
  }
}

void RoverMemory::OnRead(std::string json) {
  if (std::optional<base::DictValue> data =
          base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC)) {
    if (const base::ListValue* facts = data->FindList("facts")) {
      for (const base::Value& fact : *facts) {
        const base::DictValue* f = fact.GetIfDict();
        const std::string* id = f ? f->FindString("id") : nullptr;
        const std::string* kind = f ? f->FindString("kind") : nullptr;
        const std::string* text = f ? f->FindString("text") : nullptr;
        const std::string* updated = f ? f->FindString("updated") : nullptr;
        if (id && kind && text) {
          facts_.push_back({*id, *kind, *text, updated ? *updated : Now()});
        }
      }
    }
    if (const base::ListValue* history = data->FindList("history")) {
      for (const base::Value& turn : *history) {
        const base::DictValue* t = turn.GetIfDict();
        const std::string* user = t ? t->FindString("user") : nullptr;
        const std::string* rover = t ? t->FindString("rover") : nullptr;
        if (user && rover) {
          history_.push_back({*user, *rover});
        }
      }
    }
  }
  loaded_ = true;
  for (auto& done : std::exchange(waiting_, {})) {
    std::move(done).Run();
  }
}

void RoverMemory::AddTurn(std::string user, std::string rover) {
  history_.push_back({std::move(user), std::move(rover)});
  if (history_.size() > kHistoryTurns) {
    history_.erase(history_.begin(), history_.end() - kHistoryTurns);
  }
  Save();
}

void RoverMemory::ClearHistory() {
  history_.clear();
  Save();
}

std::string RoverMemory::Remember(std::string_view kind,
                                  std::string_view text) {
  const std::string trimmed(base::TrimWhitespaceASCII(text, base::TRIM_ALL));
  const std::string now = Now();
  for (RoverFact& fact : facts_) {
    if (base::EqualsCaseInsensitiveASCII(fact.text, trimmed)) {
      fact.kind = std::string(kind);
      fact.updated = now;
      Save();
      return fact.id;
    }
  }
  std::string id =
      base::ToLowerASCII(base::HexEncode(base::RandBytesAsVector(3)));
  facts_.push_back({id, std::string(kind), trimmed, now});
  // Over the cap, the least recently confirmed fact goes.
  std::ranges::stable_sort(facts_, std::ranges::greater(), &RoverFact::updated);
  if (facts_.size() > kMaxFacts) {
    facts_.resize(kMaxFacts);
  }
  Save();
  return id;
}

bool RoverMemory::Forget(std::string_view id) {
  const size_t removed =
      std::erase_if(facts_, [&](const RoverFact& f) { return f.id == id; });
  Save();
  return removed > 0;
}

base::ListValue RoverMemory::FactsJson() const {
  base::ListValue list;
  for (const RoverFact& f : facts_) {
    list.Append(base::DictValue()
                    .Set("id", f.id)
                    .Set("kind", f.kind)
                    .Set("text", f.text)
                    .Set("updated", f.updated));
  }
  return list;
}

base::ListValue RoverMemory::HistoryJson() const {
  base::ListValue list;
  for (const RoverTurn& t : history_) {
    list.Append(base::DictValue().Set("user", t.user).Set("rover", t.rover));
  }
  return list;
}

void RoverMemory::Save() {
  if (!loaded_) {
    return;
  }
  const std::string json =
      base::WriteJsonWithOptions(base::DictValue()
                                     .Set("facts", FactsJson())
                                     .Set("history", HistoryJson()),
                                 base::JSONWriter::OPTIONS_PRETTY_PRINT)
          .value_or("{}");
  io_->PostTask(FROM_HERE, base::BindOnce(&WriteFile, file_, json));
}

}  // namespace lunar
