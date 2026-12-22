/* Copyright (c) 2026 The Lunar Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

export const style = `
  /* Night (dark mode) first; day (light mode) overrides below. */
  :root {
    color-scheme: light dark;
    --accent: #b9aee8;
    --badge: #b9aee8;
    --text: #eceaf7;
    --muted: rgba(236, 234, 247, 0.66);
    --glass: rgba(255, 255, 255, 0.07);
    --glass-hover: rgba(255, 255, 255, 0.12);
    --line: rgba(255, 255, 255, 0.14);
    --popup: rgba(38, 33, 72, 0.96);
    --shadow: rgba(8, 6, 24, 0.5);
    --graph-bg: rgba(14, 12, 32, 0.82);
    --node: rgba(255, 255, 255, 0.1);
    --node-hover: rgba(255, 255, 255, 0.22);
    --node-line: rgba(255, 255, 255, 0.25);
    --sky: linear-gradient(180deg, #15122c 0%, #1f1b3d 45%, #2e2858 100%);
  }
  @media (prefers-color-scheme: light) {
    :root {
      --accent: #c8913a;
      --badge: #7d5216;
      --text: #2e3a4f;
      --muted: #56627a;
      --glass: rgba(255, 255, 255, 0.7);
      --glass-hover: rgba(46, 58, 79, 0.07);
      --line: rgba(46, 58, 79, 0.12);
      --popup: rgba(255, 255, 255, 0.97);
      --shadow: rgba(46, 58, 79, 0.16);
      --graph-bg: rgba(236, 242, 247, 0.88);
      --node: rgba(46, 58, 79, 0.08);
      --node-hover: rgba(46, 58, 79, 0.16);
      --node-line: rgba(46, 58, 79, 0.22);
      --sky: linear-gradient(180deg, #c6dcec 0%, #dae6ef 55%, #f3ebe1 100%);
    }
  }

  html, body, #root { height: 100%; margin: 0; }

  body {
    font-family: ui-rounded, "SF Pro Rounded", -apple-system, system-ui,
                 sans-serif;
    color: var(--text);
    background: var(--sky);
    background-attachment: fixed;
  }

  /* The sky: clouds and a soft sun by day, twinkling stars by night. */
  .sky {
    position: fixed;
    inset: 0;
    overflow: hidden;
    pointer-events: none;
  }
  .sun {
    position: absolute;
    top: -11rem;
    right: -9rem;
    width: 34rem;
    height: 34rem;
    border-radius: 50%;
    background: radial-gradient(circle, rgba(255, 238, 205, 0.55) 0%,
                rgba(255, 226, 170, 0.22) 38%, transparent 70%);
  }
  .sun::after {
    content: '';
    position: absolute;
    top: 14.5rem;
    left: 9rem;
    width: 7rem;
    height: 7rem;
    border-radius: 50%;
    background: #f6ddb0;
    opacity: 0.7;
  }
  .cloud { position: absolute; fill: #f4f7fb; }
  .cloud.c1 { top: 5%; left: 6%; width: 16rem; opacity: 0.65; }
  .cloud.c2 { top: 19%; right: 22%; width: 11rem; opacity: 0.7; }
  .cloud.c3 { bottom: 8%; left: 13%; width: 20rem; opacity: 0.75; }
  .cloud.c4 { bottom: 15%; right: 9%; width: 14rem; opacity: 0.65; }
  .cloud.c1, .cloud.c4 { animation: drift 40s ease-in-out infinite alternate; }
  .cloud.c2, .cloud.c3 {
    animation: drift 65s ease-in-out infinite alternate-reverse;
  }
  @keyframes drift {
    from { transform: translateX(-3rem); }
    to { transform: translateX(3rem); }
  }
  .star {
    position: absolute;
    border-radius: 50%;
    background: #fff6da;
    animation: twinkle ease-in-out infinite;
  }
  @keyframes twinkle {
    0%, 100% { opacity: 0.25; transform: scale(0.8); }
    50% { opacity: 1; transform: scale(1.15); }
  }
  @media (prefers-color-scheme: dark) {
    .sun, .cloud { display: none; }
  }
  @media (prefers-color-scheme: light) {
    .star { display: none; }
  }
  @media (prefers-reduced-motion: reduce) {
    .cloud, .star { animation: none; }
  }

  main {
    min-height: 100%;
    display: flex;
    flex-direction: column;
    align-items: center;
    padding: calc(14vh - 0.125rem) 1.5rem 3rem;
    box-sizing: border-box;
    gap: 1.75rem;
  }

  .search {
    position: relative;
    width: min(40rem, 100%);
  }

  main > * { position: relative; }

  main > .moon {
    width: 7rem;
    height: 7rem;
    filter: drop-shadow(0 0 2.5rem rgba(214, 207, 232, 0.35));
  }

  .clock {
    display: flex;
    flex-direction: column;
    align-items: center;
    gap: 0.25rem;
    margin: -0.5rem 0 0.5rem;
  }
  .clock time {
    font-size: 4.5rem;
    font-weight: 300;
    line-height: 1;
    letter-spacing: -0.09rem;
    font-variant-numeric: tabular-nums;
  }
  .clock span { font-size: 1.375rem; font-weight: 600; color: var(--muted); }

  .search input {
    width: 100%;
    box-sizing: border-box;
    padding: 1.125rem 1.75rem;
    font: inherit;
    font-size: 1.125rem;
    color: var(--text);
    background: var(--glass);
    border: 1px solid var(--line);
    border-radius: 999px;
    outline: none;
    backdrop-filter: blur(1.25rem);
    transition: border-color 0.15s, background 0.15s;
  }

  .search input:focus { border-color: var(--accent); }

  .search input::placeholder { color: var(--muted); }

  .suggestions {
    position: absolute;
    z-index: 1;
    left: 0;
    right: 0;
    top: calc(100% + 0.5rem);
    margin: 0;
    padding: 0.375rem;
    list-style: none;
    background: var(--popup);
    border: 1px solid var(--line);
    border-radius: 1.25rem;
    backdrop-filter: blur(1.5rem);
    box-shadow: 0 0.75rem 2rem var(--shadow);
  }

  .suggestions li {
    display: grid;
    grid-template-columns: 1.25rem auto 1fr;
    align-items: center;
    gap: 0.75rem;
    padding: 0.625rem 0.875rem;
    border-radius: 0.75rem;
    cursor: pointer;
    white-space: nowrap;
  }

  .suggestions li.selected { background: var(--glass-hover); }
  .suggestions img { width: 1rem; height: 1rem; }
  .suggestions .secondary {
    color: var(--muted);
    overflow: hidden;
    text-overflow: ellipsis;
  }

  .suggestions .badge {
    margin-right: 0.5rem;
    padding: 0.125rem 0.5rem;
    border-radius: 999px;
    font-size: 0.6875rem;
    color: var(--badge);
    background: var(--glass-hover);
  }

  .graph-toggle {
    position: fixed;
    top: 2.75rem;
    left: 50%;
    transform: translateX(-50%);
    width: 2.25rem;
    height: 2.25rem;
    display: grid;
    place-items: center;
    color: var(--muted);
    background: var(--glass);
    border: 1px solid var(--line);
    border-radius: 999px;
    cursor: pointer;
    transition: color 0.15s, background 0.15s;
  }
  .graph-toggle:hover { color: var(--accent); background: var(--glass-hover); }
  /* Graph and notes buttons side by side. */
  .graph-toggle { transform: translateX(calc(-50% - 1.375rem)); }
  .graph-toggle.notes-toggle { transform: translateX(calc(-50% + 1.375rem)); }

  .graph-leaf { cursor: pointer; }
  .graph-leaf line { stroke: var(--accent); stroke-opacity: 0.6; stroke-width: 1.2; }
  .graph-leaf circle { fill: var(--popup); stroke: var(--accent); stroke-width: 1.2; }
  .graph-leaf path {
    fill: none;
    stroke: var(--accent);
    stroke-width: 1.1;
    stroke-linejoin: round;
  }
  .graph-leaf:hover circle { fill: var(--accent); }
  .graph-leaf:hover path { stroke: var(--popup); }

  .graph {
    position: fixed;
    inset: 0;
    z-index: 10;
    background: var(--graph-bg);
    backdrop-filter: blur(0.875rem);
    animation: graph-in 0.18s ease-out;
  }
  @keyframes graph-in { from { opacity: 0; } }
  .graph svg { width: 100%; height: 100%; display: block; touch-action: none; }
  .graph-header {
    position: absolute;
    top: 1.125rem;
    left: 1.5rem;
    right: 1.5rem;
    display: flex;
    justify-content: space-between;
    align-items: center;
    color: var(--muted);
    font-size: 0.8125rem;
    pointer-events: none;
  }
  .graph-close {
    pointer-events: auto;
    width: 2rem;
    height: 2rem;
    font-size: 1.25rem;
    color: var(--text);
    background: var(--glass);
    border: 1px solid var(--line);
    border-radius: 999px;
    cursor: pointer;
  }
  .graph-link { stroke-opacity: 0.35; stroke-width: 1.2; }
  .graph-node { cursor: pointer; }
  .graph-node.tab circle {
    fill: var(--node);
    stroke: var(--node-line);
    stroke-width: 1;
    transition: fill 0.15s;
  }
  .graph-node.tab:hover circle { fill: var(--node-hover); }
  .graph-node.tab.active circle { stroke: var(--accent); stroke-width: 2; }
  .graph-node.tab.audible circle { animation: graph-pulse 1.4s ease-in-out infinite; }
  @keyframes graph-pulse { 50% { stroke: #81c995; stroke-width: 3; } }
  .graph-node.folder circle { fill-opacity: 0.85; }
  .graph-node.site circle { fill-opacity: 0.6; }
  .graph-node text {
    fill: var(--text);
    font-size: 0.75rem;
    text-anchor: middle;
    pointer-events: none;
  }
  .graph-node.site text { fill: var(--muted); font-size: 0.6875rem; }
  .graph-link.to-lunar { stroke-opacity: 0.18; }
  .graph-node.lunar { cursor: default; }
  .graph-tooltip {
    fill: var(--text);
    font-size: 0.75rem;
    paint-order: stroke;
    stroke: var(--popup);
    stroke-width: 4px;
    pointer-events: none;
  }

`
