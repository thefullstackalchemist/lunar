/* Copyright (c) 2026 The Lunar Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

// The tab graph: open tabs as dots, gathered around their folder, or around
// their site when they're in no folder. Every folder, site and lone tab hangs
// off Lunar's moon, fixed at the centre. A small force layout (repulsion,
// springs, gravity, collision) places them; click a tab to switch to it.

import * as React from 'react'

import { faviconURL } from '../lib/favicon_url'
import { Moon } from './lunar_moon'
import { OpenTab } from './lunar_tabs_proxy'

const GROUP_COLORS: Record<string, string> = {
  grey: '#9aa0a6',
  blue: '#8ab4f8',
  red: '#f28b82',
  yellow: '#fdd663',
  green: '#81c995',
  pink: '#ff8bcb',
  purple: '#c58af9',
  cyan: '#78d9ec',
  orange: '#fcad70',
}
const SITE_COLOR = 'rgba(185, 174, 232, 0.6)'
const TAB_RADIUS = 14
const LUNAR_ID = 'lunar'
const LUNAR_RADIUS = 30
const LUNAR_COLOR = '#b9aee8'

interface Node {
  id: string
  kind: 'lunar' | 'tab' | 'folder' | 'site'
  label: string
  color: string
  radius: number
  tab?: OpenTab
  x: number
  y: number
  vx: number
  vy: number
  // Pinned while dragged.
  fx: number | null
  fy: number | null
}

interface Link {
  source: Node
  target: Node
  length: number
}

interface Graph {
  nodes: Node[]
  links: Link[]
}

function hostOf(url: string) {
  try {
    return new URL(url).hostname.replace(/^www\./, '')
  } catch {
    return url
  }
}

// Builds the graph for `tabs`, keeping the positions of nodes that were
// already there so updates don't scatter the layout.
function buildGraph(
  tabs: OpenTab[],
  previous: Map<string, Node>,
  width: number,
  height: number,
): Graph {
  const nodes = new Map<string, Node>()
  const links: Link[] = []
  const node = (
    id: string,
    kind: Node['kind'],
    label: string,
    color: string,
    radius: number,
  ) => {
    let n = nodes.get(id)
    if (!n) {
      const old = previous.get(id)
      n = {
        id,
        kind,
        label,
        color,
        radius,
        x: old?.x ?? width / 2 + (Math.random() - 0.5) * width * 0.5,
        y: old?.y ?? height / 2 + (Math.random() - 0.5) * height * 0.5,
        vx: 0,
        vy: 0,
        fx: null,
        fy: null,
      }
      nodes.set(id, n)
    }
    n.label = label
    n.color = color
    return n
  }

  // Lunar at the centre, holding everything together.
  const lunar = node(LUNAR_ID, 'lunar', 'Lunar', LUNAR_COLOR, LUNAR_RADIUS)
  lunar.x = width / 2
  lunar.y = height / 2
  const toLunar = (hub: Node, length: number) => {
    if (!links.some((l) => l.source === hub && l.target === lunar)) {
      links.push({ source: hub, target: lunar, length })
    }
  }

  // Sites only get a hub when several loose tabs share them.
  const siteCounts = new Map<string, number>()
  for (const tab of tabs) {
    if (!tab.groupId) {
      const host = hostOf(tab.url.url)
      siteCounts.set(host, (siteCounts.get(host) ?? 0) + 1)
    }
  }

  for (const tab of tabs) {
    const tabNode = node(
      `tab:${tab.id}`,
      'tab',
      tab.title || hostOf(tab.url.url),
      '#ffffff',
      TAB_RADIUS,
    )
    tabNode.tab = tab
    if (tab.groupId) {
      const folder = node(
        `folder:${tab.groupId}`,
        'folder',
        tab.groupTitle || 'Folder',
        GROUP_COLORS[tab.groupColor] ?? GROUP_COLORS.grey,
        22,
      )
      links.push({ source: tabNode, target: folder, length: 70 })
      toLunar(folder, 170)
      continue
    }
    const host = hostOf(tab.url.url)
    if ((siteCounts.get(host) ?? 0) > 1) {
      const site = node(`site:${host}`, 'site', host, SITE_COLOR, 9)
      links.push({ source: tabNode, target: site, length: 50 })
      toLunar(site, 140)
    } else {
      // A lone tab is its own site.
      toLunar(tabNode, 120)
    }
  }
  return { nodes: [...nodes.values()], links }
}

// One step of the layout. `alpha` cools from 1 to 0 so the graph settles.
function step(graph: Graph, alpha: number, width: number, height: number) {
  const { nodes, links } = graph
  // Repulsion between every pair: fine for the few hundred tabs people keep.
  for (let i = 0; i < nodes.length; i++) {
    const a = nodes[i]
    for (let j = i + 1; j < nodes.length; j++) {
      const b = nodes[j]
      let dx = b.x - a.x
      let dy = b.y - a.y
      let d2 = dx * dx + dy * dy
      if (d2 === 0) {
        dx = Math.random() - 0.5
        dy = Math.random() - 0.5
        d2 = dx * dx + dy * dy
      }
      const d = Math.sqrt(d2)
      let force = (900 * alpha) / Math.max(d2, 100)
      // Collision: never overlap.
      const minDistance = a.radius + b.radius + 6
      if (d < minDistance) {
        force += ((minDistance - d) / d) * 0.5
      }
      const fx = dx * force
      const fy = dy * force
      a.vx -= fx
      a.vy -= fy
      b.vx += fx
      b.vy += fy
    }
  }
  // Springs between tabs and their hub.
  for (const { source, target, length } of links) {
    const dx = target.x - source.x
    const dy = target.y - source.y
    const d = Math.sqrt(dx * dx + dy * dy) || 1
    const pull = ((d - length) / d) * 0.1 * alpha
    source.vx += dx * pull
    source.vy += dy * pull
    target.vx -= dx * pull
    target.vy -= dy * pull
  }
  // Gravity towards the centre, and moving with friction. Lunar stays put.
  for (const n of nodes) {
    if (n.kind === 'lunar') {
      n.x = width / 2
      n.y = height / 2
      n.vx = n.vy = 0
      continue
    }
    n.vx += (width / 2 - n.x) * 0.012 * alpha
    n.vy += (height / 2 - n.y) * 0.012 * alpha
    if (n.fx !== null && n.fy !== null) {
      n.x = n.fx
      n.y = n.fy
      n.vx = n.vy = 0
      continue
    }
    n.vx *= 0.6
    n.vy *= 0.6
    n.x = Math.min(width - n.radius, Math.max(n.radius, n.x + n.vx))
    n.y = Math.min(height - n.radius, Math.max(n.radius, n.y + n.vy))
  }
}

interface Props {
  tabs: OpenTab[]
  onActivate: (tab: OpenTab) => void
  onOpenNote: (tab: OpenTab) => void
  onClose: () => void
}

// A note leaf on a tab whose page has a note; opens the note.
function NoteLeaf({ radius, onOpen }: { radius: number; onOpen: () => void }) {
  const d = radius + 7
  return (
    <g
      className='graph-leaf'
      onPointerDown={(e) => e.stopPropagation()}
      onClick={(e) => {
        e.stopPropagation()
        onOpen()
      }}
    >
      <title>Open this page's note</title>
      <line x1={radius * 0.7} y1={-radius * 0.7} x2={d * 0.8} y2={-d * 0.8} />
      <g transform={`translate(${d},${-d})`}>
        <circle r={7.5} />
        <path d='M-3 -4h4l2 2v6h-6z M-1.5 0h3 M-1.5 2h3' />
      </g>
    </g>
  )
}

export function TabGraph({ tabs, onActivate, onOpenNote, onClose }: Props) {
  const svg = React.useRef<SVGSVGElement>(null)
  const graph = React.useRef<Graph>({ nodes: [], links: [] })
  const alpha = React.useRef(1)
  const size = React.useRef({ width: window.innerWidth, height: window.innerHeight })
  const [, setFrame] = React.useState(0)
  const [hovered, setHovered] = React.useState<Node | null>(null)
  const drag = React.useRef<{ node: Node; moved: boolean } | null>(null)

  // Rebuild when tabs change, and warm the layout up again.
  React.useEffect(() => {
    const previous = new Map(graph.current.nodes.map((n) => [n.id, n]))
    const { width, height } = size.current
    graph.current = buildGraph(tabs, previous, width, height)
    alpha.current = Math.max(alpha.current, previous.size ? 0.5 : 1)
  }, [tabs])

  // Run the layout while it's warm.
  React.useEffect(() => {
    let raf = 0
    const tick = () => {
      if (alpha.current > 0.005) {
        const { width, height } = size.current
        step(graph.current, alpha.current, width, height)
        alpha.current *= 0.985
        setFrame((f) => f + 1)
      }
      raf = requestAnimationFrame(tick)
    }
    raf = requestAnimationFrame(tick)
    const onResize = () => {
      size.current = { width: window.innerWidth, height: window.innerHeight }
      alpha.current = Math.max(alpha.current, 0.3)
    }
    const onKey = (e: KeyboardEvent) => e.key === 'Escape' && onClose()
    window.addEventListener('resize', onResize)
    window.addEventListener('keydown', onKey)
    return () => {
      cancelAnimationFrame(raf)
      window.removeEventListener('resize', onResize)
      window.removeEventListener('keydown', onKey)
    }
  }, [onClose])

  const pointFor = (e: React.PointerEvent) => {
    const rect = svg.current!.getBoundingClientRect()
    return { x: e.clientX - rect.left, y: e.clientY - rect.top }
  }

  const onPointerDown = (e: React.PointerEvent, node: Node) => {
    e.stopPropagation()
    if (node.kind === 'lunar') {
      return
    }
    ;(e.target as Element).setPointerCapture(e.pointerId)
    drag.current = { node, moved: false }
  }

  const onPointerMove = (e: React.PointerEvent) => {
    if (!drag.current) {
      return
    }
    const { x, y } = pointFor(e)
    const { node } = drag.current
    if (Math.hypot(x - node.x, y - node.y) > 3) {
      drag.current.moved = true
    }
    node.fx = x
    node.fy = y
    alpha.current = Math.max(alpha.current, 0.3)
  }

  const onPointerUp = () => {
    const current = drag.current
    drag.current = null
    if (!current) {
      return
    }
    current.node.fx = current.node.fy = null
    if (!current.moved && current.node.tab) {
      onActivate(current.node.tab)
    }
  }

  const { nodes, links } = graph.current
  const folders = nodes.filter((n) => n.kind === 'folder').length

  return (
    <div className='graph' onClick={onClose}>
      <div className='graph-header' onClick={(e) => e.stopPropagation()}>
        <span>
          {tabs.length} tabs · {folders} folders
        </span>
        <button className='graph-close' onClick={onClose} title='Close (Esc)'>
          ×
        </button>
      </div>
      <svg
        ref={svg}
        onPointerMove={onPointerMove}
        onPointerUp={onPointerUp}
        onClick={(e) => e.stopPropagation()}
      >
        <defs>
          <clipPath id='favicon-clip'>
            <circle r={8} />
          </clipPath>
        </defs>
        {links.map((link, i) => (
          <line
            key={i}
            className={`graph-link${link.target.kind === 'lunar' ? ' to-lunar' : ''}`}
            x1={link.source.x}
            y1={link.source.y}
            x2={link.target.x}
            y2={link.target.y}
            stroke={link.target.color}
          />
        ))}
        {nodes.map((n) => (
          <g
            key={n.id}
            className={`graph-node ${n.kind}${n.tab?.active ? ' active' : ''}${
              n.tab?.audible ? ' audible' : ''
            }`}
            transform={`translate(${n.x},${n.y})`}
            onPointerDown={(e) => onPointerDown(e, n)}
            onPointerEnter={() => setHovered(n)}
            onPointerLeave={() => setHovered(null)}
          >
            {n.kind === 'lunar' ? (
              <Moon
                className='graph-moon'
                x={-n.radius}
                y={-n.radius}
                width={n.radius * 2}
                height={n.radius * 2}
              />
            ) : n.kind === 'tab' ? (
              <>
                <circle r={n.radius} />
                <image
                  href={faviconURL(n.tab!.url.url)}
                  x={-8}
                  y={-8}
                  width={16}
                  height={16}
                  clipPath='url(#favicon-clip)'
                />
                {n.tab!.hasNote && (
                  <NoteLeaf radius={n.radius} onOpen={() => onOpenNote(n.tab!)} />
                )}
              </>
            ) : (
              <>
                <circle r={n.radius} fill={n.color} />
                <text y={n.radius + 14}>{n.label}</text>
              </>
            )}
          </g>
        ))}
        {hovered?.kind === 'tab' && (
          <text
            className='graph-tooltip'
            x={hovered.x + hovered.radius + 8}
            y={hovered.y + 4}
          >
            {hovered.label}
          </text>
        )}
      </svg>
    </div>
  )
}
