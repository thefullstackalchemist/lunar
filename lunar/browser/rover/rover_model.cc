// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/rover/rover_model.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "net/base/net_errors.h"
#include "net/http/http_request_headers.h"
#include "net/http/http_response_headers.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/url_response_head.mojom.h"

namespace lunar {

namespace {

constexpr size_t kMaxResponseSize = 4 * 1024 * 1024;
// Local models can be slow, especially on their first, cold request.
constexpr base::TimeDelta kTimeout = base::Minutes(3);

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("lunar_rover", R"(
      semantics {
        sender: "Lunar Rover"
        description:
          "Sends the user's message to Rover's chat model: local Ollama, or "
          "OpenRouter if the user set a key and allowed cloud AI for this "
          "profile."
        trigger: "The user sends a message in Rover's panel."
        data:
          "The message, recent exchanges, facts Rover keeps about the user, "
          "and tab and bookmark titles and URLs Rover looks at. Never page "
          "content."
        destination: OTHER
      }
      policy {
        cookies_allowed: NO
        setting: "Rover's panel: data rules and models."
        policy_exception_justification: "User-initiated."
      })");

}  // namespace

RoverModel::RoverModel(
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory)
    : url_loader_factory_(std::move(url_loader_factory)) {}

RoverModel::~RoverModel() = default;

void RoverModel::Complete(const RoverModelConfig& config,
                          base::ListValue messages,
                          base::ListValue tools,
                          Callback callback) {
  base::DictValue body;
  body.Set("model", config.model);
  body.Set("messages", std::move(messages));
  body.Set("temperature", 0.3);
  if (!tools.empty()) {
    body.Set("tools", std::move(tools));
  }

  auto request = std::make_unique<network::ResourceRequest>();
  request->url = GURL(base::StrCat(
      {config.base_url.spec(), config.base_url.spec().ends_with('/') ? "" : "/",
       "chat/completions"}));
  request->method = net::HttpRequestHeaders::kPostMethod;
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  if (!config.api_key.empty()) {
    request->headers.SetHeader(net::HttpRequestHeaders::kAuthorization,
                               "Bearer " + config.api_key);
    request->headers.SetHeader("X-Title", "Lunar Rover");
  }

  auto loader =
      network::SimpleURLLoader::Create(std::move(request), kTrafficAnnotation);
  loader->AttachStringForUpload(base::WriteJson(body).value_or("{}"),
                                "application/json");
  loader->SetTimeoutDuration(kTimeout);
  loader->SetAllowHttpErrorResults(true);
  network::SimpleURLLoader* raw = loader.get();
  loaders_.push_front(std::move(loader));
  raw->DownloadToString(
      url_loader_factory_.get(),
      base::BindOnce(&RoverModel::OnResponse, weak_factory_.GetWeakPtr(),
                     loaders_.begin(), config.local, std::move(callback)),
      kMaxResponseSize);
}

void RoverModel::OnResponse(Loaders::iterator loader,
                            bool local,
                            Callback callback,
                            std::optional<std::string> body) {
  const int net_error = (*loader)->NetError();
  const int status =
      (*loader)->ResponseInfo() && (*loader)->ResponseInfo()->headers
          ? (*loader)->ResponseInfo()->headers->response_code()
          : 0;
  loaders_.erase(loader);

  std::optional<base::DictValue> json =
      body ? base::JSONReader::ReadDict(*body, base::JSON_PARSE_RFC)
           : std::nullopt;
  if (!body || (net_error != net::OK && status == 0)) {
    std::move(callback).Run(base::unexpected(
        local ? "Can't reach the local model. Is Ollama running?"
              : "Can't reach the cloud model (" +
                    net::ErrorToShortString(net_error) + ")."));
    return;
  }
  if (status != 200 || !json) {
    const std::string* message =
        json ? json->FindStringByDottedPath("error.message") : nullptr;
    std::move(callback).Run(base::unexpected(
        message ? "The model said: " + *message
                : "The model answered " + base::NumberToString(status) + "."));
    return;
  }
  const base::ListValue* choices = json->FindList("choices");
  const base::DictValue* first =
      choices && !choices->empty() ? choices->front().GetIfDict() : nullptr;
  const base::DictValue* message = first ? first->FindDict("message") : nullptr;
  if (!message) {
    std::move(callback).Run(base::unexpected("The model's answer was empty."));
    return;
  }
  std::move(callback).Run(message->Clone());
}

}  // namespace lunar
