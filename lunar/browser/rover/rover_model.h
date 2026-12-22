// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_ROVER_ROVER_MODEL_H_
#define BRAVE_LUNAR_BROWSER_ROVER_ROVER_MODEL_H_

#include <list>
#include <memory>
#include <optional>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/types/expected.h"
#include "base/values.h"
#include "url/gurl.h"

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace lunar {

// Where Rover's model is: local Ollama, or OpenRouter. Both speak the OpenAI
// chat API.
struct RoverModelConfig {
  // The API base, such as http://127.0.0.1:11434/v1.
  GURL base_url;
  std::string model;
  // Empty for Ollama.
  std::string api_key;
  bool local = true;
};

// Calls the chat completions API.
class RoverModel {
 public:
  // The reply message (role, content, tool_calls), or what went wrong.
  using Callback =
      base::OnceCallback<void(base::expected<base::DictValue, std::string>)>;

  explicit RoverModel(
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory);
  RoverModel(const RoverModel&) = delete;
  RoverModel& operator=(const RoverModel&) = delete;
  ~RoverModel();

  // `tools` are OpenAI function tools; empty for none.
  void Complete(const RoverModelConfig& config,
                base::ListValue messages,
                base::ListValue tools,
                Callback callback);

 private:
  using Loaders = std::list<std::unique_ptr<network::SimpleURLLoader>>;

  void OnResponse(Loaders::iterator loader,
                  bool local,
                  Callback callback,
                  std::optional<std::string> body);

  scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  Loaders loaders_;
  base::WeakPtrFactory<RoverModel> weak_factory_{this};
};

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_ROVER_ROVER_MODEL_H_
