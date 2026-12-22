// The chat model: local Ollama by default, OpenRouter when set up in .env and
// the profile's data rules (in Lunar) allow cloud AI. Both speak the OpenAI
// API, so one client covers them.

import { ChatOpenAI } from "@langchain/openai";

import { config } from "./config.ts";

export type Provider = "ollama" | "openrouter";

// What a profile may use: the cloud only if it's set up and allowed.
export const providerFor = (allowCloud: boolean): Provider =>
  config.provider === "openrouter" && allowCloud ? "openrouter" : "ollama";

export function createModel(provider: Provider = providerFor(false)): ChatOpenAI {
  if (provider === "openrouter") {
    if (!config.openRouterKey) {
      throw new Error("Set OPENROUTER_API_KEY in lunar/rover/.env");
    }
    return new ChatOpenAI({
      model: config.openRouterModel,
      apiKey: config.openRouterKey,
      temperature: 0.3,
      configuration: {
        baseURL: "https://openrouter.ai/api/v1",
        defaultHeaders: { "X-Title": "Lunar Rover" },
      },
    });
  }
  return new ChatOpenAI({
    model: config.ollamaModel,
    apiKey: "ollama",
    temperature: 0.3,
    configuration: { baseURL: config.ollamaUrl },
  });
}

export const modelName = (provider: Provider = providerFor(false)) =>
  provider === "openrouter"
    ? `OpenRouter · ${config.openRouterModel}`
    : `Ollama · ${config.ollamaModel} (local)`;
