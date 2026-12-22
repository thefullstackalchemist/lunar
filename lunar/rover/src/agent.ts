// A rover: a LangGraph agent with Lunar's browser tools (over MCP) and its
// memory tools.
//
//   START → agent ⇄ tools → END
//
// The tools node pauses (LangGraph `interrupt`) before anything that changes
// tabs, and resumes only when the user approves in the panel.

import { randomUUID } from "node:crypto";
import { readFileSync } from "node:fs";
import { join } from "node:path";

import { AIMessage, HumanMessage, SystemMessage, ToolMessage } from "@langchain/core/messages";
import type { BaseMessage } from "@langchain/core/messages";
import type { ToolCall } from "@langchain/core/messages/tool";
import type { StructuredToolInterface } from "@langchain/core/tools";
import { tool } from "@langchain/core/tools";
import {
  Command,
  END,
  interrupt,
  MemorySaver,
  MessagesAnnotation,
  START,
  StateGraph,
} from "@langchain/langgraph";
import { ToolNode, toolsCondition } from "@langchain/langgraph/prebuilt";
import { MultiServerMCPClient } from "@langchain/mcp-adapters";
import { z } from "zod";

import { config, memoryFile, profileDir } from "./config.ts";
import { FACT_KINDS, Memory } from "./memory.ts";
import { createModel, modelName, providerFor, type Provider } from "./model.ts";
import { learnFromBrowser, reflect } from "./reflect.ts";

export interface RoverSpec {
  name: string;
  persona: string;
}

// More rovers later (research, shopping, ...): each gets its own memory.
export const ROVERS: Record<string, RoverSpec> = {
  rover: {
    name: "Rover",
    persona: "the assistant built into Lunar, the user's web browser",
  },
};

// Tools that only look (or just show a tab). Every other tool changes
// something, so the user approves each call first; new tools are safe by
// default.
// Read by Rover itself, never offered to the model.
const INTERNAL_TOOLS = new Set(["get_data_rules"]);

// Tabs unused this long are offered for tidying.
const STALE_MINUTES = Number(process.env.ROVER_STALE_DAYS ?? 7) * 24 * 60;

interface BrowserTab {
  id: number;
  title: string;
  url: string;
  active: boolean;
  pinned: boolean;
  audible: boolean;
  idle_minutes?: number;
}

const NO_APPROVAL = new Set([
  "list_tabs",
  "list_folders",
  "list_bookmarks",
  "list_bookmark_folders",
  "get_tab_details",
  "switch_to_tab",
  "remember",
  "forget",
]);

// What the panel shows while waiting for approval.
export interface Pending {
  summary: string;
  items: string[];
  verb: string;
}

export type Answer = { reply: string; tools: string[] } | { pending: Pending };

interface Waiting {
  pending: Pending;
  // Carries on after the user decides.
  resume: (approve: boolean) => Promise<Answer>;
}

type RunConfig = { configurable: { thread_id: string }; recursionLimit: number };

type Graph = ReturnType<Rover["buildGraph"]>;
type GraphInput = Parameters<Graph["invoke"]>[0];

const text = (output: unknown): string =>
  typeof output === "string"
    ? output
    : Array.isArray(output)
      ? output.map((p) => (typeof p === "string" ? p : (p?.text ?? ""))).join("")
      : JSON.stringify(output);

const plural = (n: number, word: string) => `${n} ${word}${n === 1 ? "" : "s"}`;

export class Rover {
  readonly memory: Memory;
  readonly #profile: string;
  readonly #spec: RoverSpec;
  readonly #models = new Map<Provider, ReturnType<typeof createModel>>();
  // The profile's rule, read from Lunar; local only until known.
  #allowCloud = false;
  #graphProvider?: Provider;
  readonly #checkpointer = new MemorySaver();
  #mcp?: MultiServerMCPClient;
  #browserTools: StructuredToolInterface[] = [];
  #lastToolLoad = 0;
  #graph?: Graph;
  #waiting?: Waiting;

  constructor(profile: string, id = "rover") {
    this.#profile = profile;
    this.#spec = ROVERS[id] ?? ROVERS.rover;
    this.memory = new Memory(memoryFile(profile, id));
  }

  get browserConnected(): boolean {
    return this.#browserTools.length > 0;
  }

  get pending(): Pending | undefined {
    return this.#waiting?.pending;
  }

  get provider(): Provider {
    return providerFor(this.#allowCloud);
  }

  get modelName(): string {
    return modelName(this.provider);
  }

  get #model() {
    const provider = this.provider;
    let model = this.#models.get(provider);
    if (!model) {
      model = createModel(provider);
      this.#models.set(provider, model);
    }
    return model;
  }

  // Reads the profile's data rules from Lunar. If Lunar can't say, Rover
  // stays local.
  async loadRules(): Promise<void> {
    try {
      const rules = (await this.#callBrowser("get_data_rules")) as { allow_cloud_ai?: boolean } | undefined;
      this.#allowCloud = rules?.allow_cloud_ai === true;
    } catch {
      this.#allowCloud = false;
    }
  }

  // Tabs the user hasn't looked at for a while, that nothing depends on.
  async staleTabs(): Promise<BrowserTab[]> {
    const tabs = ((await this.#callBrowser("list_tabs").catch(() => [])) ?? []) as BrowserTab[];
    return tabs.filter((t) => !t.active && !t.pinned && !t.audible && (t.idle_minutes ?? 0) >= STALE_MINUTES);
  }

  // Offers to close stale tabs: worked out here, not by the model, and
  // nothing closes until the user approves the card.
  async tidy(): Promise<Answer> {
    await this.connect();
    const stale = await this.staleTabs();
    if (!stale.length) {
      return { reply: "Nothing to tidy: you've used every open tab in the last week.", tools: [] };
    }
    const days = Math.round(STALE_MINUTES / 1440);
    const pending: Pending = {
      summary: `Close ${plural(stale.length, "tab")} you haven't used in ${plural(days, "day")}? They stay in History.`,
      items: stale.map((t) => t.title || t.url),
      verb: "Close",
    };
    const ids = stale.map((t) => t.id);
    this.#waiting = {
      pending,
      resume: async (approve) => {
        if (!approve) {
          return { reply: "Okay, I left them open.", tools: [] };
        }
        const result = (await this.#callBrowser("close_tabs", { tab_ids: ids })) as { closed?: number } | undefined;
        return { reply: `Closed ${plural(result?.closed ?? 0, "tab")}. They're in History if you need them.`, tools: ["close_tabs"] };
      },
    };
    return { pending };
  }

  // Connects to Lunar if it isn't yet (Lunar may start after Rover).
  async connect(): Promise<void> {
    if (this.#browserTools.length || Date.now() - this.#lastToolLoad < 30_000) {
      return;
    }
    this.#lastToolLoad = Date.now();
    try {
      const token = readFileSync(join(profileDir(this.#profile), "Lunar MCP Token"), "utf8").trim();
      this.#mcp = new MultiServerMCPClient({
        mcpServers: {
          lunar: {
            transport: "http",
            url: config.lunarMcpUrl,
            headers: { Authorization: `Bearer ${token}` },
          },
        },
        prefixToolNameWithServerName: false,
      });
      this.#browserTools = await this.#mcp.getTools();
      this.#graph = undefined;
    } catch (e) {
      console.warn(`Rover: Lunar isn't reachable (${(e as Error).message}); no browser tools.`);
    }
  }

  async #callBrowser(name: string, args: Record<string, unknown> = {}): Promise<unknown> {
    const t = this.#browserTools.find((t) => t.name === name);
    return t ? JSON.parse(text(await t.invoke(args))) : undefined;
  }

  // Turns changes into something the user can read and approve. Built from
  // the call's arguments, not from what the model says it will do.
  async #describe(calls: ToolCall[]): Promise<Pending> {
    const names = new Set(calls.map((c) => c.name));
    const usesBookmarks = ["update_bookmark", "delete_bookmarks", "add_bookmark", "create_bookmark_folder"]
      .some((n) => names.has(n));
    const [tabs, folders, bookmarks, bookmarkFolders] = await Promise.all([
      this.#callBrowser("list_tabs"),
      names.has("update_folder") ? this.#callBrowser("list_folders") : undefined,
      usesBookmarks ? this.#callBrowser("list_bookmarks") : undefined,
      usesBookmarks ? this.#callBrowser("list_bookmark_folders") : undefined,
    ]) as [
      { id: number; title: string }[] | undefined,
      { id: string; title: string }[] | undefined,
      { id: number; title: string }[] | undefined,
      { id: number; path: string }[] | undefined,
    ];
    const tabTitle = (id: unknown) => tabs?.find((t) => t.id === id)?.title || `Tab ${id}`;
    const folderTitle = (id: unknown) => folders?.find((f) => f.id === id)?.title || "untitled";
    const bookmarkFolder = (id: unknown) =>
      id === undefined ? "Other bookmarks" : (bookmarkFolders?.find((f) => f.id === id)?.path ?? `folder ${id}`);
    const bookmarkFolderOf = (id: unknown) => bookmarkFolders?.find((f) => f.id === id);
    const bookmarkName = (id: unknown) =>
      bookmarks?.find((b) => b.id === id)?.title
        ?? bookmarkFolderOf(id)?.path.split(" / ").at(-1)
        ?? `Bookmark ${id}`;

    const parts: string[] = [];
    const items: string[] = [];
    const verbs: string[] = [];
    for (const { name, args } of calls) {
      const tabIds = (args.tab_ids ?? []) as number[];
      switch (name) {
        case "close_tabs":
          parts.push(`Close ${plural(tabIds.length, "tab")}`);
          items.push(...tabIds.map(tabTitle));
          verbs.push("Close");
          break;
        case "move_tabs_to_folder":
          parts.push(`Move ${plural(tabIds.length, "tab")} to the “${args.folder}” folder`);
          items.push(...tabIds.map(tabTitle));
          verbs.push("Move");
          break;
        case "open_tabs": {
          const urls = ((args.urls ?? []) as string[]).slice(0, 10);
          parts.push(`Open ${plural(urls.length, "tab")}`);
          items.push(...urls);
          verbs.push("Open");
          break;
        }
        case "update_tabs": {
          const actions = [
            args.pinned === true ? "pin" : args.pinned === false ? "unpin" : "",
            args.muted === true ? "mute" : args.muted === false ? "unmute" : "",
            args.reload ? "reload" : "",
            args.leave_folder ? "take out of their folder" : "",
          ].filter(Boolean);
          const what = actions.join(", ") || "change";
          parts.push(`${what[0].toUpperCase()}${what.slice(1)} ${plural(tabIds.length, "tab")}`);
          items.push(...tabIds.map(tabTitle));
          verbs.push(actions.length === 1 ? `${actions[0][0].toUpperCase()}${actions[0].slice(1)}` : "Apply");
          break;
        }
        case "update_folder": {
          const folder = `the “${folderTitle(args.folder_id)}” folder`;
          const changes = [
            args.title ? `rename ${folder} to “${args.title}”` : "",
            args.color ? `make ${args.title ? "it" : folder} ${args.color}` : "",
            args.ungroup ? `ungroup ${args.title || args.color ? "it" : folder} (its tabs stay open)` : "",
          ].filter(Boolean).join(" and ");
          parts.push(`${changes[0]?.toUpperCase() ?? ""}${changes.slice(1)}`);
          verbs.push(args.ungroup ? "Ungroup" : args.title ? "Rename" : "Apply");
          break;
        }
        case "add_bookmark":
          parts.push(`Bookmark ${args.tab_id !== undefined ? `“${tabTitle(args.tab_id)}”` : `${args.url}`} in ${bookmarkFolder(args.folder_id)}`);
          verbs.push("Bookmark");
          break;
        case "create_bookmark_folder":
          parts.push(`Create the bookmark folder “${args.title}” in ${bookmarkFolder(args.parent_id)}`);
          verbs.push("Create");
          break;
        case "update_bookmark": {
          const changes = [
            args.title ? `rename it to “${args.title}”` : "",
            args.url ? `change its address to ${args.url}` : "",
            args.folder_id !== undefined ? `move it to ${bookmarkFolder(args.folder_id)}` : "",
          ].filter(Boolean).join(", ");
          parts.push(`For “${bookmarkName(args.id)}”: ${changes}`);
          verbs.push("Save");
          break;
        }
        case "delete_bookmarks": {
          const ids = (args.ids ?? []) as number[];
          parts.push(`Delete ${plural(ids.length, "bookmark")}`);
          items.push(...ids.map((id) =>
            bookmarkFolderOf(id) ? `${bookmarkName(id)} (folder and everything in it)` : bookmarkName(id)));
          verbs.push("Delete");
          break;
        }
        default:
          parts.push(`Run ${name} with ${JSON.stringify(args)}`);
          verbs.push("Do it");
      }
    }
    return {
      summary: `${parts.join(", then ")}?`,
      items,
      verb: verbs.length === 1 ? verbs[0] : "Do it",
    };
  }

  #memoryTools(): StructuredToolInterface[] {
    return [
      tool(
        async ({ kind, text }) => `Remembered [${this.memory.remember(kind, text).id}].`,
        {
          name: "remember",
          description: "Saves a lasting fact about the user when they ask you to remember something.",
          schema: z.object({ kind: z.enum(FACT_KINDS), text: z.string() }),
        },
      ),
      tool(
        async ({ id }) => (this.memory.forget(id) ? "Forgotten." : "No fact has that id."),
        {
          name: "forget",
          description: "Deletes a fact about the user, by its id, when they ask you to forget it.",
          schema: z.object({ id: z.string() }),
        },
      ),
    ];
  }

  buildGraph() {
    this.#graphProvider = this.provider;
    const tools = [
      ...this.#browserTools.filter((t) => !INTERNAL_TOOLS.has(t.name)),
      ...this.#memoryTools(),
    ];
    const model = this.#model.bindTools(tools);
    const toolNode = new ToolNode(tools);

    // Runs the requested tools, after the user's approval for changes. On
    // approval LangGraph runs this node again, and `interrupt` returns the
    // user's answer instead of pausing.
    const runTools = async (state: typeof MessagesAnnotation.State) => {
      const last = state.messages.at(-1) as AIMessage;
      const calls = last.tool_calls ?? [];
      const changes = calls.filter((c) => !NO_APPROVAL.has(c.name));
      if (changes.length) {
        const approved = interrupt(await this.#describe(changes)) as boolean;
        if (!approved) {
          return {
            messages: calls.map((c) => new ToolMessage({
              tool_call_id: c.id ?? "",
              content: "The user declined. Don't do it; say it was cancelled.",
            })),
          };
        }
      }
      return toolNode.invoke(state);
    };

    return new StateGraph(MessagesAnnotation)
      .addNode("agent", async (state) => ({ messages: [await model.invoke(state.messages)] }))
      .addNode("tools", runTools)
      .addEdge(START, "agent")
      .addConditionalEdges("agent", toolsCondition, ["tools", END])
      .addEdge("tools", "agent")
      .compile({ checkpointer: this.#checkpointer });
  }

  #systemPrompt(): string {
    const facts = this.memory.facts.map((f) => `- [${f.id}] (${f.kind}) ${f.text}`).join("\n");
    return `You are ${this.#spec.name}, ${this.#spec.persona}. Today is ${new Date().toDateString()}.
${this.browserConnected
  ? `Tools show the user's open tabs, tab folders and bookmarks: titles, URLs and page <head> metadata only, never page content. Use them when the question is about what the user has open or saved. Each tab has idle_minutes: how long since the user last looked at it.
You can switch to tabs, open tabs (web addresses or searches), close tabs, pin, mute or reload them, move them into folders, rename, recolor or ungroup folders, and add, rename, move or delete bookmarks and bookmark folders. Lunar shows the user an approval card before any change, so call those tools directly: don't ask for confirmation in text first.`
  : "You can't see the browser right now (Lunar isn't running)."}
Answer only the user's latest message; earlier messages are context. Be brief and direct.

What you know about the user from earlier conversations (use it to tailor answers, don't recite it):
${facts || "- nothing yet"}
When the user asks you to remember or forget something, use the remember or forget tool.`;
  }

  async chat(message: string): Promise<Answer> {
    await this.connect();
    await this.loadRules();
    // Rebuilt when the profile's rule switches between local and cloud.
    if (!this.#graph || this.#graphProvider !== this.provider) {
      this.#graph = this.buildGraph();
    }
    // A new message drops a change the user didn't approve.
    this.#waiting = undefined;
    const messages: BaseMessage[] = [new SystemMessage(this.#systemPrompt())];
    for (const turn of this.memory.history) {
      messages.push(new HumanMessage(turn.user), new AIMessage(turn.rover));
    }
    messages.push(new HumanMessage(message));
    const runConfig = { configurable: { thread_id: randomUUID() }, recursionLimit: 12 };
    return this.#run({ messages }, runConfig, message, messages.length);
  }

  async confirm(approve: boolean): Promise<Answer> {
    const waiting = this.#waiting;
    if (!waiting) {
      throw new Error("Nothing is waiting for approval.");
    }
    this.#waiting = undefined;
    return waiting.resume(approve);
  }

  async #run(
    input: GraphInput,
    runConfig: RunConfig,
    message: string,
    start: number,
    graph: Graph = this.#graph!,
  ): Promise<Answer> {
    const result = await graph.invoke(input, runConfig);
    const snapshot = await graph.getState(runConfig);
    const interrupts = snapshot.tasks.flatMap((t) => t.interrupts ?? []);
    if (interrupts.length) {
      const pending = interrupts[0].value as Pending;
      this.#waiting = {
        pending,
        // The same graph resumes, even if the rule changed meanwhile.
        resume: (approve) => this.#run(
          new Command({ resume: approve }) as GraphInput, runConfig, message, start, graph),
      };
      return { pending };
    }

    const added = result.messages.slice(start);
    const reply = added.at(-1)?.text ?? "";
    const tools = added.flatMap((m) =>
      AIMessage.isInstance(m) ? (m.tool_calls ?? []).map((c) => c.name) : []);
    this.memory.addTurn(message, reply);
    // Learn in the background; the answer doesn't wait for it.
    reflect(this.#model, this.memory, message, reply).catch((e) =>
      console.warn(`Rover: couldn't update memory (${(e as Error).message})`));
    return { reply, tools };
  }

  // Reads bookmarks and open tabs (titles and sites only) and learns from them.
  async learn(): Promise<number> {
    await this.connect();
    await this.loadRules();
    const site = (url: string) => { try { return new URL(url).host; } catch { return ""; } };
    const bookmarks = ((await this.#callBrowser("list_bookmarks")) ?? []) as
      { folder: string; title: string; url: string }[];
    const tabs = ((await this.#callBrowser("list_tabs")) ?? []) as
      { folder?: { title: string }; title: string; url: string }[];
    // Too little to learn from; small models guess instead.
    if (bookmarks.length + tabs.length < 10) {
      throw new Error("Not enough bookmarks and tabs to learn from yet");
    }
    const lines = [
      ...bookmarks.slice(0, 200).map((b) => `${b.folder} | ${b.title} | ${site(b.url)}`),
      ...tabs.map((t) => `open tab${t.folder ? ` in ${t.folder.title}` : ""} | ${t.title} | ${site(t.url)}`),
    ];
    return learnFromBrowser(this.#model, this.memory, lines.join("\n"));
  }

  async close(): Promise<void> {
    await this.#mcp?.close();
  }
}
