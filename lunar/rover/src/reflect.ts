// Learning about the user without keeping transcripts: after each exchange a
// separate, tool-less model call updates the fact list (add / remove), and
// the exchange itself is forgotten once it falls out of the last N.

import type { ChatOpenAI } from "@langchain/openai";
import { z } from "zod";

import { FACT_KINDS, type Memory } from "./memory.ts";

const Update = z.object({
  add: z.array(z.object({ kind: z.enum(FACT_KINDS), text: z.string().min(3).max(200) })).max(8),
  remove: z.array(z.string()).max(8),
});

const RULES = `Keep only durable things worth knowing in future conversations:
- priority: what the user cares about getting done or seeing first
- interest: topics, projects, technologies they follow
- habit: how they browse, work, organise tabs and bookmarks
- preference: tone, answer format, tools they like or dislike
- about: facts about them they chose to share (role, location, ...)
Only record what the information below actually shows. Never invent, never guess from a single site or tab.
Skip one-off requests, anything already known, and secrets (passwords, keys, health, money, addresses) unless they asked you to remember it.
Remove ids of facts that the new information shows are wrong or outdated.
Reply with JSON only, in this shape: {"add":[{"kind":"<one of the kinds above>","text":"<the fact, under 12 words>"}],"remove":["<id>"]}
Most of the time there is nothing to add: {"add":[],"remove":[]}`;

const known = (memory: Memory) =>
  memory.facts.map((f) => `${f.id}: (${f.kind}) ${f.text}`).join("\n") || "(none yet)";

async function update(
  model: ChatOpenAI,
  memory: Memory,
  prompt: string,
  canRemove = true,
): Promise<number> {
  const reply = await model.invoke(prompt);
  const text = reply.text;
  const json = text.slice(text.indexOf("{"), text.lastIndexOf("}") + 1);
  const parsed = Update.safeParse(JSON.parse(json || "{}"));
  if (!parsed.success) {
    return 0;
  }
  if (canRemove) {
    parsed.data.remove.forEach((id) => memory.forget(id));
  }
  parsed.data.add.forEach((f) => memory.remember(f.kind, f.text));
  return parsed.data.add.length;
}

export async function reflect(model: ChatOpenAI, memory: Memory, user: string, rover: string) {
  return update(
    model,
    memory,
    `You keep a short profile of the user for Rover, the assistant in their browser.
Known facts (id: (kind) text):
${known(memory)}

Latest exchange. Learn only from what the USER wrote; Rover's reply is context, not facts about the user.
User: ${user}
Rover: ${rover}

${RULES}`,
  );
}

// Learns habits and interests from bookmarks and open tabs (titles and hosts).
// Add-only: browsing data can't override what the user said.
export async function learnFromBrowser(model: ChatOpenAI, memory: Memory, browser: string) {
  return update(
    model,
    memory,
    `You keep a short profile of the user for Rover, the assistant in their browser.
Known facts (id: (kind) text):
${known(memory)}

Their bookmarks and open tabs (folder | title | site):
${browser}

From these, note at most 8 durable interests, priorities and habits (how they organise and what they keep). Don't list individual sites.

${RULES}`,
    false,
  );
}
