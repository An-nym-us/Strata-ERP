// The tab's debug mode: `?debug=1` turns it on, `?debug=0` off, and sessionStorage remembers it for
// the tab. It keeps the flag and its address, and asks the server for nothing.
import { reactive } from 'vue'

const KEY = 'strata.debug' // what the tab remembers: '1' on, '0' off

// The one flag every debug card reads.
export const debugMode = reactive({ on: false })

// What an address says of debug mode: true for debug=1, false for debug=0, and null when neither
// the hash's query nor the page's own query says either (another value, such as assets, says nothing).
export function debugFromAddress(search, hash) {
  const inHash = String(hash || '').split('?').slice(1).join('?')
  for (const query of [inHash, String(search || '').replace(/^\?/u, '')]) {
    const value = new URLSearchParams(query).get('debug')
    if (value === '1') {
      return true
    }
    if (value === '0') {
      return false
    }
  }
  return null
}

// What the tab has remembered; a storage that refuses to be read means off.
function rememberedDebug() {
  try {
    return sessionStorage.getItem(KEY) === '1'
  } catch {
    return false
  }
}

// What the tab remembers now.
function rememberDebug(on) {
  try {
    sessionStorage.setItem(KEY, on ? '1' : '0')
  } catch {
    // Storage full or refused: the flag still holds while this screen is open.
  }
}

// Takes the flag from the address: a setting there is remembered for the tab; without one the
// tab's remembered setting stands. `search` and `hash` default to this page's address.
export function applyDebugAddress(search, hash) {
  const here = typeof location === 'undefined' ? { search: '', hash: '' } : location
  const said = debugFromAddress(search === undefined ? here.search : search, hash === undefined ? here.hash : hash)
  if (said === null) {
    debugMode.on = rememberedDebug()
  } else {
    debugMode.on = said
    rememberDebug(said)
  }
  return debugMode.on
}

// The hash's query without a debug word, so the page's own `?debug=` stands alone and the screen
// keeps its place.
function hashWithoutDebug(hash) {
  const text = String(hash || '')
  const mark = text.indexOf('?')
  if (mark < 0) {
    return text
  }
  const query = new URLSearchParams(text.slice(mark + 1))
  if (!query.has('debug')) {
    return text
  }
  query.delete('debug')
  const left = query.toString()
  return text.slice(0, mark) + (left ? `?${left}` : '')
}

// The address that turns debug mode on or off for this page: `?debug=1` or `?debug=0` before the
// hash, with the page's other query words and the screen's own place after the hash kept.
export function debugAddress(on) {
  const here = typeof location === 'undefined' ? { search: '', hash: '' } : location
  const query = new URLSearchParams(here.search || '')
  query.set('debug', on ? '1' : '0')
  return `?${query.toString()}${hashWithoutDebug(here.hash)}`
}

// Leaves debug mode for the tab: off now, remembered as off, and the address changed so a reload
// does not turn it on again (the screen stays where it is).
export function leaveDebugMode() {
  debugMode.on = false
  rememberDebug(false)
  if (typeof history !== 'undefined' && typeof history.replaceState === 'function') {
    history.replaceState(history.state ?? null, '', debugAddress(false))
  }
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
