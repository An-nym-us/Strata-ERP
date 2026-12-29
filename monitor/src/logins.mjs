// Logins for the page: the viewers of monitor.conf, sessions kept in this process only (the hub is one program; a restart
// asks everybody to log in again), and limits on tries that slow a guesser down without locking a viewer out: wrong tries
// count against the address they come from, and a browser that logged in before is counted by itself.
import { createHash, createHmac, randomBytes, timingSafeEqual } from 'node:crypto'

import { countedAddress, networksOf } from './addresses.mjs'
import { hasPasswordLength, hashPassword, newRandomKey } from './keys.mjs'
import { createPasswordChecks } from './password-checks.mjs'
import { createWindowCounts } from './window-counts.mjs'

export const SESSION_HOURS = 12
// Sessions one viewer may have at a time; one more ends the oldest.
export const MOST_SESSIONS = 20
export const BROWSER_DAYS = 90
export const MOST_LOGIN_LENGTH = 64
// Tries that may go wrong within a minute before one has to wait: at one login from one address or one known browser, at
// all logins together from one address, and from its whole network.
export const TRIES_BEFORE_WAITING = 5
export const TRIES_OF_ADDRESS = 30
export const TRIES_OF_NETWORK = 120
// The first of these while a login has that many wrong tries from anywhere: one each, so that many addresses together get no
// further, and the viewer's right password is still taken from an address of their own.
export const TRIES_UNDER_ATTACK = 1
const WAIT_MS = 60 * 1000
// A key stays counted only for a wrong password, and a minute has room for some thousand checks; what was not checked gives
// its keys back. So many are never reached.
const MOST_COUNTED = 20000
// How long whoever finds the line of password checks full is asked to wait.
const FULL_LINE_SECONDS = 5

// The cookies' names: a session's, and the one by which a browser that logged in before is known again, sent with a login
// only. Over HTTPS the names have a prefix with which no other host of the same domain can set them.
export function cookieNames(secure) {
  return { session: `${secure ? '__Host-' : ''}monitor_session`, browser: `${secure ? '__Secure-' : ''}monitor_browser` }
}

// What an unknown login is checked against, so that it takes as long as a known one and does not say which exist.
const NOBODY = hashPassword('no viewer has this password at all')

// A session's token is kept only as its hash: what is in memory does not open the page.
function tokenHash(token) {
  return createHash('sha256').update(token, 'utf8').digest('base64url')
}

// What proves that a browser logged in as `login`: a MAC with the viewer's own password hash as its key, which nobody but
// the hub has, so it holds over a restart and ends when the password changes.
// review: the proof gives a browser tries of its own and never a session; login, end and number are all under the MAC.
function browserProof(login, stored, until, number) {
  return createHmac('sha256', stored).update(JSON.stringify(['monitor_browser', login, until, number]), 'utf8').digest('base64url')
}

// The cookie's text for a browser that just logged in.
function newBrowserText(login, stored, nowMs) {
  const until = nowMs + (BROWSER_DAYS * 24 * 3600 * 1000)
  const number = randomBytes(16).toString('base64url')
  return `${until}.${number}.${browserProof(login, stored, until, number)}`
}

// The number of a browser that logged in as `login` before, or null for a text that proves nothing.
function browserNumber(text, login, stored, nowMs) {
  const found = /^(\d{1,15})\.([A-Za-z0-9_-]{22})\.([A-Za-z0-9_-]{43})$/u.exec(text)
  if (!found) {
    return null
  }
  const [, until, number, proof] = found
  const right = timingSafeEqual(Buffer.from(proof), Buffer.from(browserProof(login, stored, Number(until), number)))
  return right && Number(until) > nowMs ? number : null
}

// Every value a request has for a cookie: another host of the same domain, or another path, may have set one of the name too.
export function cookiesOf(request, name) {
  const header = request?.headers?.cookie
  if (typeof header !== 'string') {
    return []
  }
  return header
    .split(';')
    .map((part) => [part.indexOf('='), part])
    .filter(([at, part]) => at > 0 && part.slice(0, at).trim() === name)
    .map(([at, part]) => part.slice(at + 1).trim())
}

// The viewers' sessions: only the hashes of their tokens.
function createSessions({ viewers, clock }) {
  const sessions = new Map() // token hash -> { login, until }, the oldest first
  return {
    begin(login) {
      const own = [...sessions].filter(([, session]) => session.login === login)
      for (const [key] of own.slice(0, Math.max(0, own.length + 1 - MOST_SESSIONS))) {
        sessions.delete(key)
      }
      const token = newRandomKey()
      sessions.set(tokenHash(token), { login, until: clock() + (SESSION_HOURS * 3600 * 1000) })
      return token
    },
    // { login, id } of a token's session, or null; a viewer taken out of monitor.conf has none.
    of(token) {
      const key = tokenHash(token)
      const session = sessions.get(key)
      if (!session || session.until <= clock() || !viewers.has(session.login)) {
        sessions.delete(key)
        return null
      }
      return { login: session.login, id: key }
    },
    end: (token) => sessions.delete(tokenHash(token)),
  }
}

// What wrong tries are counted by, each with its limit: a known browser by itself, anybody else by their address with the
// login, by the address alone and by its network. A neighbour behind the same address can so not use up a viewer's tries
// without naming their login, and no one site guesses at everybody.
function limitsOf({ number, address, about, isUnderAttack }) {
  if (number !== null) {
    return [[`browser:${number}`, TRIES_BEFORE_WAITING]]
  }
  const counted = countedAddress(address)
  return [
    [`pair:${counted} ${about}`, isUnderAttack ? TRIES_UNDER_ATTACK : TRIES_BEFORE_WAITING],
    [`address:${counted}`, TRIES_OF_ADDRESS],
    ...networksOf(address).slice(0, 1).map((network) => [`network:${network}`, TRIES_OF_NETWORK]),
  ]
}

// Whether what was sent can be a viewer's login and password at all. That says nothing about which logins exist.
function canLogIn(login, password) {
  return typeof login === 'string' && login.length > 0 && login.length <= MOST_LOGIN_LENGTH && hasPasswordLength(password)
}

// The viewers' logins. `viewers` maps a login to its password hash; `clock` gives the time in milliseconds; `checkPassword`
// is the line their passwords are checked in.
export function createLogins({ viewers, clock = () => Date.now(), checkPassword = createPasswordChecks() }) {
  const sessions = createSessions({ viewers, clock })
  const tries = createWindowCounts({ clock, milliseconds: WAIT_MS, most: MOST_COUNTED })
  // The first valid session among a request's cookies, as { login, id }, or null.
  const sessionOf = (request, secure) =>
    cookiesOf(request, cookieNames(secure).session).reduce((found, token) => found ?? sessions.of(token), null)
  return {
    // Whether anybody may log in at all: without viewers nobody sees the page.
    get any() {
      return viewers.size > 0
    },
    // { token, browser } of a new session, { wait: seconds, full } after too many wrong tries or when too many wait for
    // their check (`full`), or null for a wrong login or password. `address` is who asked (addresses.mjs), `browsers` the
    // texts of its browser cookies, `signal` says when it is gone and `whenKnown` hears that the browser is a known one.
    // A try counts as wrong while it is looked at, so many at once are not let through before the first is known.
    async logIn(login, password, { address, browsers = [], signal, whenKnown = () => {} }) {
      if (!canLogIn(login, password)) {
        return null
      }
      const stored = viewers.get(login)
      const number = browsers.reduce((found, text) => found ?? browserNumber(text, login, stored ?? NOBODY, clock()), null)
      if (number !== null) {
        whenKnown()
      }
      const about = `login:${login}`
      const limits = limitsOf({ number, address, about, isUnderAttack: tries.of(about).count >= TRIES_BEFORE_WAITING })
      const waits = limits.map(([key, most]) => [tries.of(key), most]).filter(([seen, most]) => seen.count >= most)
      if (waits.length) {
        return { wait: Math.max(...waits.map(([seen]) => seen.seconds)), full: false }
      }
      const counted = [...limits.map(([key]) => key), about].map((key) => tries.add(key))
      const takeBack = () => counted.forEach((seen) => seen && tries.takeBack(seen))
      const group = number === null ? networksOf(address)[0] ?? address : login
      const right = counted.includes(null) ? null : await checkPassword(password, stored ?? NOBODY, { known: number !== null, group, signal })
      if (right === null) {
        takeBack()
        return { wait: FULL_LINE_SECONDS, full: true }
      }
      if (!right || stored === undefined) {
        return null
      }
      takeBack()
      if (signal?.aborted) { // it hung up while it was checked: nobody is there to be given a session
        return { wait: FULL_LINE_SECONDS, full: true }
      }
      return { token: sessions.begin(login), browser: newBrowserText(login, stored, clock()) }
    },
    sessionOf,
    logOut(request, secure) {
      for (const token of cookiesOf(request, cookieNames(secure).session)) {
        sessions.end(token)
      }
    },
  }
}
