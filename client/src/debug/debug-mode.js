// What an address says of the tab, remembered for it by sessionStorage: `?debug=1` turns debug mode on, `?debug=0` off; and
// `?changes=0` shows the screens as the apps have them, without what was changed of their XML here (the way back into one
// such a change spoiled), `?changes=1` with it again. It keeps the flags and their address, and asks the server for nothing.
import { reactive } from 'vue'

const kept = (word) => `strata.${word}` // where the tab remembers what an address said of `word`: '1' on, '0' off

// The one flag every debug card reads.
export const debugMode = reactive({ on: false })
// Whether the screens are asked for with the changes made to them here. Only for who may change them the server heeds it.
export const screenChanges = reactive({ on: true })

// What an address says of debug mode, or of another `word`: true for debug=1, false for debug=0, and null when neither
// the hash's query nor the page's own query says either (another value, such as assets, says nothing).
export function debugFromAddress(search, hash, word = 'debug') {
  const inHash = String(hash || '').split('?').slice(1).join('?')
  for (const query of [inHash, String(search || '').replace(/^\?/u, '')]) {
    const value = new URLSearchParams(query).get(word)
    if (value === '1') {
      return true
    }
    if (value === '0') {
      return false
    }
  }
  return null
}

// What the tab has remembered; `usual` where that is nothing, or its storage refuses to be read.
function remembered(word, usual) {
  try {
    return (sessionStorage.getItem(kept(word)) ?? (usual ? '1' : '0')) === '1'
  } catch {
    return usual
  }
}

// What the tab remembers now.
function remember(word, on) {
  try {
    sessionStorage.setItem(kept(word), on ? '1' : '0')
  } catch {
    // Storage full or refused: the flag still holds while this screen is open.
  }
}

// Takes a flag from the address: a setting there is remembered for the tab; without one the
// tab's remembered setting stands.
function applyWord(flag, word, usual, search, hash) {
  const said = debugFromAddress(search, hash, word)
  flag.on = said === null ? remembered(word, usual) : said
  if (said !== null) {
    remember(word, said)
  }
}

// Takes both flags from the address, and gives whether debug mode is on. `search` and `hash` default to this page's address.
export function applyDebugAddress(search, hash) {
  const here = typeof location === 'undefined' ? { search: '', hash: '' } : location
  const place = [search === undefined ? here.search : search, hash === undefined ? here.hash : hash]
  applyWord(debugMode, 'debug', false, ...place)
  applyWord(screenChanges, 'changes', true, ...place)
  return debugMode.on
}

// The hash's query without `word`, so the page's own `?debug=` stands alone and the screen
// keeps its place.
function hashWithout(word, hash) {
  const text = String(hash || '')
  const mark = text.indexOf('?')
  if (mark < 0) {
    return text
  }
  const query = new URLSearchParams(text.slice(mark + 1))
  if (!query.has(word)) {
    return text
  }
  query.delete(word)
  const left = query.toString()
  return text.slice(0, mark) + (left ? `?${left}` : '')
}

// The address that turns debug mode (or what `word` stands for) on or off for this page: `?debug=1` or `?debug=0` before the
// hash, with the page's other query words and the screen's own place after the hash kept.
export function debugAddress(on, word = 'debug') {
  const here = typeof location === 'undefined' ? { search: '', hash: '' } : location
  const query = new URLSearchParams(here.search || '')
  query.set(word, on ? '1' : '0')
  return `?${query.toString()}${hashWithout(word, here.hash)}`
}

// Remembers for the tab what `word` is now, and has the address say the same.
function settle(word, on) {
  remember(word, on)
  if (typeof history !== 'undefined' && typeof history.replaceState === 'function') {
    history.replaceState(history.state ?? null, '', debugAddress(on, word))
  }
}

// Leaves debug mode for the tab: off now, remembered as off, and the address changed so a reload
// does not turn it on again (the screen stays where it is).
export function leaveDebugMode() {
  debugMode.on = false
  settle('debug', false)
}

// Shows the screens with the changes made to them here, or without, for the tab, as the address then says.
export function useScreenChanges(on) {
  screenChanges.on = on
  settle('changes', on)
}

// Keeps the flag in step with the address while the page is open: changing the query after the hash
// fires hashchange without loading the page again. Returns the function that stops following.
export function followDebugAddress() {
  if (typeof window === 'undefined' || typeof window.addEventListener !== 'function') {
    return () => {}
  }
  const target = window
  applyDebugAddress(target.location.search, target.location.hash)
  const follow = () => applyDebugAddress(target.location.search, target.location.hash)
  target.addEventListener('hashchange', follow)
  target.addEventListener('popstate', follow)
  return () => {
    target.removeEventListener('hashchange', follow)
    target.removeEventListener('popstate', follow)
  }
}
