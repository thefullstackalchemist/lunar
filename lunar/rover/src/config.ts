// Rover's settings. Override any of them in lunar/rover/.env (git-ignored).

import { existsSync } from "node:fs";
import { homedir } from "node:os";
import { join } from "node:path";

const root = new URL("..", import.meta.url).pathname;
if (existsSync(join(root, ".env"))) {
  process.loadEnvFile(join(root, ".env"));
}
const env = process.env;

const userDataDir =
  env.LUNAR_USER_DATA ??
  join(homedir(), "Library/Application Support/Lunar/Lunar-Development");

export const config = {
  root,
  port: 47138,
  lunarMcpUrl: "http://127.0.0.1:47137/mcp",
  userDataDir,
  // The terminal chat's Lunar profile ("Default" is General). In the panel,
  // each profile has its own Rover.
  defaultProfile: env.ROVER_PROFILE ?? "Default",
  // Exchanges (question + answer) sent with each message, and kept.
  historyTurns: Number(env.ROVER_HISTORY_TURNS ?? 6),
  // Most facts Rover keeps about the user.
  maxFacts: Number(env.ROVER_MAX_FACTS ?? 40),
  // "ollama" (local, nothing leaves the machine) or "openrouter".
  provider: env.ROVER_PROVIDER === "openrouter" ? "openrouter" : "ollama",
  ollamaUrl: env.OLLAMA_URL ?? "http://127.0.0.1:11434/v1",
  ollamaModel: env.ROVER_OLLAMA_MODEL ?? "qwen2.5:7b-instruct",
  openRouterKey: env.OPENROUTER_API_KEY,
  openRouterModel: env.ROVER_OPENROUTER_MODEL ?? "anthropic/claude-haiku-4.5",
} as const;

export const profileDir = (profile: string) => join(userDataDir, profile);

export const memoryFile = (profile: string, rover: string) =>
  join(profileDir(profile), "Rover", `${rover}.json`);
