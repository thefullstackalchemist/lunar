// Rover's process. Lunar starts it (see brave/lunar/browser/rover) and its
// only client is the chrome://rover panel: requests need that Origin and the
// secret Lunar made for this run. It exits when Lunar does.

import { timingSafeEqual } from "node:crypto";
import { existsSync } from "node:fs";
import { createServer, type IncomingMessage, type ServerResponse } from "node:http";

import { Rover } from "./agent.ts";
import { config, profileDir } from "./config.ts";
import { modelName } from "./model.ts";

const SECRET = process.env.ROVER_SECRET ?? "";
if (!SECRET) {
  console.error("Rover is started by Lunar. For a chat in the terminal: npm run chat");
  process.exit(1);
}

// Exit with Lunar, even if it crashes.
const parent = Number(process.env.ROVER_PARENT_PID);
if (parent) {
  setInterval(() => {
    try {
      process.kill(parent, 0);
    } catch {
      process.exit(0);
    }
  }, 5_000).unref();
}

const HOST = `127.0.0.1:${config.port}`;
const PAGE = "chrome://rover";
const CORS = {
  "Access-Control-Allow-Origin": PAGE,
  "Access-Control-Allow-Methods": "GET, POST, DELETE",
  "Access-Control-Allow-Headers": "Content-Type, X-Rover-Secret, X-Rover-Profile",
  "Access-Control-Max-Age": "600",
  Vary: "Origin",
};

// One Rover per Lunar profile.
const rovers = new Map<string, Rover>();
function roverFor(profile: string): Rover | undefined {
  if (!/^[\w .-]+$/.test(profile) || profile.startsWith(".") || !existsSync(profileDir(profile))) {
    return undefined;
  }
  let rover = rovers.get(profile);
  if (!rover) {
    rover = new Rover(profile);
    rovers.set(profile, rover);
  }
  return rover;
}

// One request at a time, so memory updates don't interleave.
let queue: Promise<unknown> = Promise.resolve();
const serial = <T>(fn: () => Promise<T>): Promise<T> => {
  const next = queue.then(fn);
  queue = next.catch(() => {});
  return next;
};

function send(res: ServerResponse, status: number, body?: unknown) {
  res.writeHead(status, { ...CORS, "Content-Type": "application/json", "Cache-Control": "no-store" });
  res.end(body === undefined ? "" : JSON.stringify(body));
}

function secretMatches(given: string | string[] | undefined): boolean {
  if (typeof given !== "string" || given.length !== SECRET.length) {
    return false;
  }
  return timingSafeEqual(Buffer.from(given), Buffer.from(SECRET));
}

async function readJson(req: IncomingMessage): Promise<Record<string, unknown>> {
  let body = "";
  for await (const chunk of req) {
    body += chunk;
    if (body.length > 64_000) {
      throw new Error("Too long");
    }
  }
  return JSON.parse(body || "{}");
}

const state = async (rover: Rover) => ({
  model: rover.modelName,
  // Cloud AI is set up in .env; whether a profile may use it is Lunar's rule.
  cloudAvailable: config.provider === "openrouter",
  browser: rover.browserConnected,
  stale: (await rover.staleTabs()).length,
  facts: rover.memory.facts,
  history: rover.memory.history,
  pending: rover.pending,
});

createServer(async (req, res) => {
  if (req.headers.host !== HOST || req.headers.origin !== PAGE) {
    return send(res, 403);
  }
  if (req.method === "OPTIONS") {
    return send(res, 204);
  }
  if (!secretMatches(req.headers["x-rover-secret"])) {
    return send(res, 401);
  }
  const rover = roverFor(String(req.headers["x-rover-profile"] ?? ""));
  if (!rover) {
    return send(res, 400, { error: "Unknown profile" });
  }
  const path = new URL(req.url ?? "/", `http://${HOST}`).pathname;
  try {
    if (req.method === "GET" && path === "/api/state") {
      await rover.connect();
      await rover.loadRules();
      return send(res, 200, await state(rover));
    }
    if (req.method === "POST" && path === "/api/chat") {
      const { message } = await readJson(req);
      if (typeof message !== "string" || !message.trim()) {
        return send(res, 400);
      }
      return send(res, 200, await serial(() => rover.chat(message.trim())));
    }
    if (req.method === "POST" && path === "/api/confirm") {
      const { approve } = await readJson(req);
      return send(res, 200, await serial(() => rover.confirm(approve === true)));
    }
    if (req.method === "POST" && path === "/api/new") {
      rover.memory.clearHistory();
      return send(res, 200, await state(rover));
    }
    if (req.method === "POST" && path === "/api/tidy") {
      return send(res, 200, await serial(() => rover.tidy()));
    }
    if (req.method === "POST" && path === "/api/learn") {
      const added = await serial(() => rover.learn());
      return send(res, 200, { added, ...(await state(rover)) });
    }
    const fact = path.match(/^\/api\/facts\/([\w-]+)$/);
    if (req.method === "DELETE" && fact) {
      rover.memory.forget(fact[1]);
      return send(res, 200, await state(rover));
    }
    send(res, 404);
  } catch (e) {
    console.error(e);
    send(res, 500, { error: (e as Error).message });
  }
}).listen(config.port, "127.0.0.1", () => {
  console.log(`Rover is listening on ${HOST} (${modelName()})`);
});

for (const signal of ["SIGINT", "SIGTERM"] as const) {
  process.on(signal, () =>
    Promise.all([...rovers.values()].map((r) => r.close())).finally(() => process.exit(0)));
}
