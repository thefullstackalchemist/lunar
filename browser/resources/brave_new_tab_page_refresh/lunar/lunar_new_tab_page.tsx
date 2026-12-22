/* Copyright (c) 2026 The Lunar Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

// Lunar's new tab page: a pastel sky (clouds by day, stars by night, after
// the browser's light or dark mode), a clock and one search box. Typing
// shows open tabs, then address bar suggestions.

import * as React from 'react'
import { createRoot } from 'react-dom/client'

import { createSearchStore } from '../state/browser_search_store'
import { AutocompleteMatch, ClickEvent } from '../state/search_store'
import { faviconURL } from '../lib/favicon_url'
import { Moon } from './lunar_moon'
import { TabGraph } from './lunar_tab_graph'
import { LunarTabsProxy, OpenTab } from './lunar_tabs_proxy'
import { style } from './lunar_new_tab_page.style'

const inputKey = 'lunar'
const maxSuggestions = 6

const search = createSearchStore()
const tabsProxy = LunarTabsProxy.getInstance()

function toClickEvent(e: React.KeyboardEvent | React.MouseEvent): ClickEvent {
  return {
    button: 'button' in e ? e.button : 0,
    altKey: e.altKey,
    ctrlKey: e.ctrlKey,
    metaKey: e.metaKey,
    shiftKey: e.shiftKey,
  }
}

// Matches, and whether they arrived after the last query was sent: Enter
// must not open a suggestion left over from shorter text.
function useSearchMatches(query: string) {
  const [state, setState] =
      React.useState({ matches: [] as AutocompleteMatch[], fresh: false })
  React.useEffect(() => {
    search.getState().actions.setActiveSearchInputKey(inputKey)
    return search.addListener((s) =>
      setState({ matches: s.searchMatches, fresh: true }))
  }, [])
  React.useEffect(() => {
    setState((s) => ({ ...s, fresh: false }))
  }, [query])
  return state
}

function useOpenTabs() {
  const [tabs, setTabs] = React.useState<OpenTab[]>([])
  React.useEffect(() => {
    let timer = 0
    const load = async () => setTabs((await tabsProxy.handler.getOpenTabs()).tabs)
    const id = tabsProxy.callbackRouter.onTabsChanged.addListener(() => {
      window.clearTimeout(timer)
      timer = window.setTimeout(load, 100)
    })
    load()
    return () => {
      tabsProxy.callbackRouter.removeListener(id)
    }
  }, [])
  return tabs
}

// A page with lines.
function NotesIcon() {
  return (
    <svg viewBox='0 0 24 24' width='18' height='18' aria-hidden='true'>
      <g fill='none' stroke='currentColor' strokeWidth='1.6'
         strokeLinejoin='round' strokeLinecap='round'>
        <path d='M6 3.5h8l4 4v13H6z' />
        <path d='M14 3.5v4h4M9 12h6M9 15.5h6' />
      </g>
    </svg>
  )
}

// Three connected dots.
function GraphIcon() {
  return (
    <svg viewBox='0 0 24 24' width='18' height='18' aria-hidden='true'>
      <g fill='none' stroke='currentColor' strokeWidth='1.6'>
        <line x1='6' y1='17' x2='12' y2='7' />
        <line x1='12' y1='7' x2='18' y2='16' />
        <line x1='6' y1='17' x2='18' y2='16' />
      </g>
      <g fill='currentColor'>
        <circle cx='12' cy='6.5' r='2.6' />
        <circle cx='5.5' cy='17.5' r='2.6' />
        <circle cx='18.5' cy='16.5' r='2.6' />
      </g>
    </svg>
  )
}

// The sky behind the page. Both layers render; CSS shows the clouds in light
// mode and the stars in dark mode. Star positions are fixed per load.
const stars = Array.from({ length: 90 }, (_, i) => {
  const r = (n: number) => {
    const x = Math.sin(i * 12.9898 + n * 78.233) * 43758.5453
    return x - Math.floor(x)
  }
  const size = 1.5 + r(1) * 2.2
  return {
    left: `${(r(2) * 100).toFixed(2)}%`,
    top: `${(r(3) * 100).toFixed(2)}%`,
    width: `${size.toFixed(1)}px`,
    height: `${size.toFixed(1)}px`,
    animationDuration: `${(2.5 + r(4) * 4).toFixed(1)}s`,
    animationDelay: `-${(r(5) * 6).toFixed(1)}s`,
  }
})

function Cloud({ className }: { className: string }) {
  return (
    <svg className={`cloud ${className}`} viewBox='0 0 210 100'
         aria-hidden='true'>
      <circle cx='62' cy='58' r='32' />
      <circle cx='104' cy='44' r='40' />
      <circle cx='148' cy='62' r='28' />
      <rect x='28' y='58' width='150' height='34' rx='17' />
    </svg>
  )
}

function Sky() {
  return (
    <div className='sky' aria-hidden='true'>
      <div className='sun' />
      <Cloud className='c1' />
      <Cloud className='c2' />
      <Cloud className='c3' />
      <Cloud className='c4' />
      {stars.map((style, i) => <span key={i} className='star' style={style} />)}
    </div>
  )
}

function greeting(hour: number) {
  return hour < 5 ? 'Good night' : hour < 12 ? 'Good morning'
       : hour < 18 ? 'Good afternoon' : 'Good evening'
}

function useNow() {
  const [now, setNow] = React.useState(() => new Date())
  React.useEffect(() => {
    const id = window.setInterval(() => setNow(new Date()), 10_000)
    return () => window.clearInterval(id)
  }, [])
  return now
}

function hostOf(url: string) {
  try {
    return new URL(url).host
  } catch {
    return url
  }
}

function matchesQuery(tab: OpenTab, words: string[]) {
  const text = (tab.title + ' ' + tab.url.url).toLowerCase()
  return words.every((word) => text.includes(word))
}

const maxTabResults = 3

type Result =
  | { kind: 'tab'; tab: OpenTab }
  | { kind: 'match'; match: AutocompleteMatch; index: number }

function App() {
  const [query, setQuery] = React.useState('')
  // The row picked with the keys or mouse; null means the default row.
  const [picked, setPicked] = React.useState<number | null>(null)
  const { matches, fresh } = useSearchMatches(query)
  const tabs = useOpenTabs()
  const now = useNow()
  const [showGraph, setShowGraph] = React.useState(false)
  const closeGraph = React.useCallback(() => setShowGraph(false), [])

  const trimmed = query.trim()
  const words = trimmed.toLowerCase().split(/\s+/).filter(Boolean)
  // A tab whose site or title starts with the text comes first, so typing a
  // site you already have open switches to it instead of opening a
  // duplicate. Next is the address bar's own best match: the site for
  // "github.com" or a visited "youtube", a search for anything else.
  const tabHits = words.length
    ? tabs.filter((t) => matchesQuery(t, words)).slice(0, maxTabResults)
    : []
  const isClose = (t: OpenTab) => {
    const q = trimmed.toLowerCase()
    return hostOf(t.url.url).replace(/^www\./, '').startsWith(q) ||
        t.title.toLowerCase().startsWith(q)
  }
  const matchResults: Result[] = words.length
    ? matches.slice(0, maxSuggestions)
        .map((match, index): Result => ({ kind: 'match', match, index }))
    : []
  const asTab = (tab: OpenTab): Result => ({ kind: 'tab', tab })
  const results: Result[] = [
    ...tabHits.filter(isClose).map(asTab),
    ...matchResults.slice(0, 1),
    ...tabHits.filter((t) => !isClose(t)).map(asTab),
    ...matchResults.slice(1),
  ]
  const first = results[0]
  const firstIsDefault = !first
    ? false
    : first.kind === 'tab'
      ? isClose(first.tab)
      : fresh && first.match.allowedToBeDefaultMatch
  const defaultRow = firstIsDefault ? 0 : -1
  const selected = picked ?? defaultRow

  React.useEffect(() => {
    const { actions } = search.getState()
    setPicked(null)
    if (trimmed) {
      // No engine: full address bar results, not one engine's keyword mode.
      actions.queryAutocomplete(query, '')
    } else {
      actions.stopAutocomplete()
    }
  }, [query])

  function open(result: Result, e: React.KeyboardEvent | React.MouseEvent) {
    if (result.kind === 'tab') {
      tabsProxy.handler.activateTab(result.tab.id)
    } else {
      search.getState().actions.openAutocompleteMatch(
          result.index, toClickEvent(e))
    }
  }

  async function submit(e: React.KeyboardEvent) {
    const { actions, defaultSearchEngine } = search.getState()
    const row = results[selected]
    // A suggestion from older text is not opened; the text itself is.
    if (row && (row.kind === 'tab' || fresh)) {
      open(row, e)
      return
    }
    if (!trimmed) {
      return
    }
    const url = await actions.getUrlFromSearchInput(trimmed)
    if (url) {
      actions.openUrlFromSearch(url, toClickEvent(e))
    } else {
      actions.openSearch(trimmed, defaultSearchEngine, toClickEvent(e))
    }
  }

  function onKeyDown(e: React.KeyboardEvent) {
    if (e.key === 'ArrowDown') {
      e.preventDefault()
      setPicked(Math.min(selected + 1, results.length - 1))
    } else if (e.key === 'ArrowUp') {
      e.preventDefault()
      setPicked(Math.max(selected - 1, -1))
    } else if (e.key === 'Tab' && results.length) {
      // Tab and Shift+Tab walk the suggestions, wrapping around, instead of
      // leaving the box for the browser's address bar.
      e.preventDefault()
      const n = results.length
      const i = selected
      setPicked(e.shiftKey ? (i <= 0 ? n - 1 : i - 1) : (i + 1) % n)
    } else if (e.key === 'Enter') {
      submit(e)
    } else if (e.key === 'Escape') {
      setQuery('')
    }
  }

  return (
    <main>
      <button
        className='graph-toggle'
        title='Tab graph'
        aria-label='Show open tabs as a graph'
        onClick={() => setShowGraph(true)}
      >
        <GraphIcon />
      </button>
      <button
        className='graph-toggle notes-toggle'
        title='Notes'
        aria-label='Open notes'
        onClick={() => tabsProxy.handler.openNotes(0)}
      >
        <NotesIcon />
      </button>
      <Sky />
      <Moon />
      <div className='clock'>
        <time>
          {now.toLocaleTimeString([], { hour: 'numeric', minute: '2-digit' })}
        </time>
        <span>{greeting(now.getHours())}</span>
      </div>
      <div className='search'>
        <input
          autoFocus
          spellCheck={false}
          placeholder='Search or type a URL'
          value={query}
          onChange={(e) => setQuery(e.target.value)}
          onKeyDown={onKeyDown}
        />
        {results.length > 0 && (
          <ul className='suggestions'>
            {results.map((result, i) => (
              <li
                key={result.kind === 'tab' ? `tab-${result.tab.id}` : i}
                className={i === selected ? 'selected' : ''}
                onMouseEnter={() => setPicked(i)}
                onClick={(e) => open(result, e)}
              >
                {result.kind === 'tab' ? (
                  <>
                    <img src={faviconURL(result.tab.url.url)} />
                    <span className='primary'>
                      {result.tab.title || hostOf(result.tab.url.url)}
                    </span>
                    <span className='secondary'>
                      <span className='badge'>Switch to tab</span>
                      {hostOf(result.tab.url.url)}
                    </span>
                  </>
                ) : (
                  <>
                    {result.match.iconUrl ? <img src={result.match.iconUrl} />
                                          : <span />}
                    <span className='primary'>
                      {result.match.suggestTemplate.primaryText.text}
                    </span>
                    <span className='secondary'>
                      {result.match.suggestTemplate.secondaryText?.text}
                    </span>
                  </>
                )}
              </li>
            ))}
          </ul>
        )}
      </div>
      {showGraph && (
        <TabGraph
          tabs={tabs}
          onActivate={(tab) => tabsProxy.handler.activateTab(tab.id)}
          onOpenNote={(tab) => tabsProxy.handler.openNotes(tab.id)}
          onClose={closeGraph}
        />
      )}
    </main>
  )
}

const styleElement = document.createElement('style')
styleElement.textContent = style
document.head.appendChild(styleElement)

createRoot(document.getElementById('root')!).render(<App />)
