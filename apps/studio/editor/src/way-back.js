// Where in the client a person was when they opened Studio from a screen, kept for this tab of the browser: leaving Studio
// takes them back there.
const KEY = 'studio.from'

// Only a place inside the client's own page: never an address to go to.
const isPlace = (from) => typeof from === 'string' && from.startsWith('#/')

export const rememberPlace = (from) => sessionStorage.setItem(KEY, isPlace(from) ? location.pathname + from : '')

export const forgetPlace = () => sessionStorage.removeItem(KEY)

// Gives it once; home when Studio was opened from a menu.
export function placeBefore() {
  const from = sessionStorage.getItem(KEY) || ''
  forgetPlace()
  return /^\/(?!\/)[^#\\]*#\//u.test(from) ? from : '/'
}
