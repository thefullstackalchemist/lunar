// What Rover remembers, per profile and per rover:
//  - history: only the last N exchanges, as plain text (no tool output);
//  - facts: a short, capped list of durable things about the user.
// Stored as JSON readable only by the user.

import { randomUUID } from "node:crypto";
import { existsSync, mkdirSync, readFileSync, renameSync, writeFileSync } from "node:fs";
import { dirname } from "node:path";

import { config } from "./config.ts";

export const FACT_KINDS = ["priority", "interest", "habit", "preference", "about"] as const;
export type FactKind = (typeof FACT_KINDS)[number];

export interface Fact {
  id: string;
  kind: FactKind;
  text: string;
  updated: string;
}

export interface Turn {
  user: string;
  rover: string;
}

interface Data {
  facts: Fact[];
  history: Turn[];
}

export class Memory {
  readonly #file: string;
  #data: Data = { facts: [], history: [] };

  constructor(file: string) {
    this.#file = file;
    if (existsSync(file)) {
      this.#data = { ...this.#data, ...JSON.parse(readFileSync(file, "utf8")) };
    }
  }

  get facts(): readonly Fact[] {
    return this.#data.facts;
  }

  get history(): readonly Turn[] {
    return this.#data.history;
  }

  addTurn(user: string, rover: string): void {
    this.#data.history.push({ user, rover });
    this.#data.history = this.#data.history.slice(-config.historyTurns);
    this.#save();
  }

  clearHistory(): void {
    this.#data.history = [];
    this.#save();
  }

  remember(kind: FactKind, text: string): Fact {
    const now = new Date().toISOString();
    const same = this.#data.facts.find(
      (f) => f.text.toLowerCase() === text.trim().toLowerCase(),
    );
    if (same) {
      same.kind = kind;
      same.updated = now;
      this.#save();
      return same;
    }
    const fact = { id: randomUUID().slice(0, 6), kind, text: text.trim(), updated: now };
    this.#data.facts.push(fact);
    // Over the cap, the least recently confirmed fact goes.
    this.#data.facts.sort((a, b) => b.updated.localeCompare(a.updated));
    this.#data.facts = this.#data.facts.slice(0, config.maxFacts);
    this.#save();
    return fact;
  }

  forget(id: string): boolean {
    const before = this.#data.facts.length;
    this.#data.facts = this.#data.facts.filter((f) => f.id !== id);
    this.#save();
    return this.#data.facts.length < before;
  }

  #save(): void {
    mkdirSync(dirname(this.#file), { recursive: true, mode: 0o700 });
    const tmp = `${this.#file}.tmp`;
    writeFileSync(tmp, JSON.stringify(this.#data, null, 2), { mode: 0o600 });
    renameSync(tmp, this.#file);
  }
}
