// Chat with Rover in the terminal: pnpm chat (or npm run chat).

import { createInterface } from "node:readline/promises";

import { Rover } from "./agent.ts";
import { config } from "./config.ts";
import { modelName } from "./model.ts";

const rover = new Rover(config.defaultProfile);
const rl = createInterface({ input: process.stdin, output: process.stdout });
console.log(`Rover (${modelName()}). Commands: /facts, /forget <id>, /learn, /new, /exit`);

for (;;) {
  const line = (await rl.question("\nyou › ")).trim();
  if (!line) continue;
  if (line === "/exit") break;
  try {
    if (line === "/facts") {
      rover.memory.facts.forEach((f) => console.log(`  [${f.id}] (${f.kind}) ${f.text}`));
      if (!rover.memory.facts.length) console.log("  Nothing yet.");
    } else if (line.startsWith("/forget ")) {
      console.log(rover.memory.forget(line.slice(8).trim()) ? "  Forgotten." : "  No such id.");
    } else if (line === "/learn") {
      console.log(`  Learned ${await rover.learn()} new things.`);
    } else if (line === "/new") {
      rover.memory.clearHistory();
      console.log("  New conversation (facts kept).");
    } else {
      let answer = await rover.chat(line);
      // Changes to tabs wait for a yes.
      while ("pending" in answer) {
        console.log(`  ${answer.pending.summary}`);
        answer.pending.items.forEach((item) => console.log(`    - ${item}`));
        const yes = (await rl.question(`  ${answer.pending.verb}? [y/N] `)).trim().toLowerCase() === "y";
        answer = await rover.confirm(yes);
      }
      if (answer.tools.length) console.log(`  (used: ${[...new Set(answer.tools)].join(", ")})`);
      console.log(`\nrover › ${answer.reply}`);
    }
  } catch (e) {
    console.log(`  Error: ${(e as Error).message}`);
  }
}
rl.close();
await rover.close();
