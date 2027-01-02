// Serves the fixed monitor page files, report intake and read/delete APIs with security headers, to whoever logged in.
import { readFileSync } from 'node:fs'
import { createServer } from 'node:http'
import { createServer as createSecureServer } from 'node:https'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

import { createProxyList, senderOf } from './addresses.mjs'
import { BODY_TIME_MS, SERVER_TIMES, TLS_LIMITS, limitConnections } from './connections.mjs'
import { allowLogin, allowReport, needsSecureCookie, pageSessionOf } from './guard.mjs'
import { createHistorySlots } from './history-slots.mjs'
import { readRequestBody } from './http-body.mjs'
import { BROWSER_DAYS, SESSION_HOURS, cookieNames, cookiesOf } from './logins.mjs'
import { isValidSourceName } from './names.mjs'
import { createNotes } from './notes.mjs'
import { reportTiming, reportWindowSeconds, withReportRates } from './rates.mjs'
import { REPORT_LIMIT_BYTES, reportValidationError, withExactDiskSizes } from './report.mjs'
import { createReporters } from './reporters.mjs'
import { SERIES_POINT_LIMIT, readSeriesParameters, resolutionForMinutes, thinEvenly } from './series.mjs'
import { DEFAULT_SILENT_AFTER_SECONDS } from './sources.mjs'
import { SourceKindConflictError } from './storage.mjs'

export const REPORT_MIN_INTERVAL_MS = 500
const WRONG_KEY = 'the report key is not the one of this server'

const PAGE_DIRECTORY = fileURLToPath(new URL('../page/', import.meta.url))
const FIXED_PAGE_FILES = [
  { path: '/', file: 'index.html', contentType: 'text/html; charset=utf-8' },
  { path: '/page.js', file: 'page.js', contentType: 'text/javascript; charset=utf-8' },
  { path: '/page.css', file: 'page.css', contentType: 'text/css; charset=utf-8' },
  { path: '/login', file: 'login.html', contentType: 'text/html; charset=utf-8' },
  { path: '/login.js', file: 'login.js', contentType: 'text/javascript; charset=utf-8' },
]
// What the login page needs, which whoever has not logged in may fetch.
const LOGIN_FILES = new Set(['/login', '/login.js', '/page.css'])
const LOGIN_LIMIT_BYTES = 4096

// Adds the three headers every answer must carry, including errors and empty answers.
function applySecurityHeaders(response) {
  response.setHeader('Content-Security-Policy', "default-src 'self'; frame-ancestors 'none'")
  response.setHeader('X-Content-Type-Options', 'nosniff')
  response.setHeader('Referrer-Policy', 'no-referrer')
}

// Sends a JSON error or API object, which nothing on the way keeps, with the security headers already set on the response.
function sendJson(response, status, body, extraHeaders = {}) {
  const payload = Buffer.from(JSON.stringify(body))
  response.writeHead(status, {
    'Content-Type': 'application/json; charset=utf-8',
    'Content-Length': payload.length,
    'Cache-Control': 'no-store',
    ...extraHeaders,
  })
  response.end(payload)
}

// Sends a no-content answer, keeping the security headers set before routing.
function sendEmpty(response, status) {
  response.writeHead(status)
  response.end()
}

// Answers a known path used with the wrong HTTP method.
function sendMethodNotAllowed(response, allowed) {
  sendJson(response, 405, { error: 'Method not allowed' }, { Allow: allowed })
}

// Splits a raw request target without decoding or normalizing its path; fixed path matching happens after this.
function splitRequestTarget(target) {
  const questionAt = target.indexOf('?')
  return questionAt < 0 ? { path: target, query: '' } : { path: target.slice(0, questionAt), query: target.slice(questionAt + 1) }
}

// Reads the injected clock as a valid Date so tests and production share one time source.
function readClock(clock) {
  const value = clock()
  const date = value instanceof Date ? value : new Date(value)
  if (!Number.isFinite(date.getTime())) {
    throw new Error('monitor clock must return a valid date')
  }
  return date
}

// Loads only the three files named in the fixed list; no request path ever reaches the filesystem.
function loadFixedPageFiles() {
  return new Map(
    FIXED_PAGE_FILES.map((entry) => [
      entry.path,
      { body: readFileSync(join(PAGE_DIRECTORY, entry.file)), contentType: entry.contentType },
    ]),
  )
}

// Delivers one fixed file only to a GET request whose raw path exactly matches the list.
function servePageFile(request, response, path, pageFiles) {
  if (request.method !== 'GET') {
    sendMethodNotAllowed(response, 'GET')
    return
  }
  const file = pageFiles.get(path)
  response.writeHead(200, {
    'Content-Type': file.contentType,
    'Content-Length': file.body.length,
    'Cache-Control': 'no-cache',
  })
  response.end(file.body)
}

// Handles GET /api/overview with fresh liveness computed from the injected clock.
async function serveOverview(response, context) {
  const now = readClock(context.clock)
  const sources = await context.store.listOverview(now, context.silentAfterSeconds)
  sendJson(response, 200, {
    generated_at: now.toISOString(),
    silent_after_seconds: context.silentAfterSeconds,
    sources,
  })
}

// Handles GET /api/series, validates the query and thins stored points before they leave the hub. `session` is whose it is.
async function serveSeries(response, query, session, context) {
  let parameters
  try {
    parameters = readSeriesParameters(new URLSearchParams(query))
  } catch (error) {
    sendJson(response, 400, { error: error.message })
    return
  }
  if (!context.history.take(session.id)) {
    sendJson(response, 429, { error: 'too many history requests at once' }, { 'Retry-After': '1' })
    return
  }
  const now = readClock(context.clock)
  let points
  try {
    points = await context.store.listSeries({ ...parameters, now })
  } finally {
    context.history.giveBack(session.id)
  }
  sendJson(response, 200, {
    generated_at: now.toISOString(),
    ...parameters,
    resolution_seconds: resolutionForMinutes(parameters.minutes),
    points: thinEvenly(points, SERIES_POINT_LIMIT),
  })
}

// Handles DELETE /api/source/<name>, accepting only a valid decoded source name.
async function serveSourceDeletion(request, response, path, session, context) {
  if (request.method !== 'DELETE') {
    sendMethodNotAllowed(response, 'DELETE')
    return
  }
  let name
  try {
    name = decodeURIComponent(path.slice('/api/source/'.length))
  } catch {
    sendJson(response, 400, { error: 'source name is not valid' })
    return
  }
  if (!isValidSourceName(name)) {
    sendJson(response, 400, { error: 'source name is not valid' })
    return
  }
  const removed = await context.store.deleteSource(name)
  if (removed) {
    context.say(`monitor: ${session.login} removed the source "${name}" and its history`)
    sendEmpty(response, 204)
  } else {
    sendJson(response, 404, { error: 'Source not found' })
  }
}

// The body of a request as text within a size and a time, or null when it was answered here already. What is left of a
// body refused for its time is not read: the connection ends with the answer. The time is the hub's own, beside Node's for a whole
// request, so that a body alone has less and the answer has the hub's headers.
async function readBodyText(request, response, limitBytes, context) {
  if (request.headers.expect !== undefined) {
    response.writeContinue() // only now, so that who is refused before this never sends the body
  }
  const received = await readRequestBody(request, limitBytes, BODY_TIME_MS, context.timers)
  if (received.aborted) { // untested (always so): who went away hears no answer, whatever is sent
    response.destroy()
  } else if (received.tooLarge) {
    sendJson(response, 400, { error: `body must not exceed ${limitBytes} bytes` }, { Connection: 'close' })
  } else if (received.tooLate) {
    sendJson(response, 408, { error: 'body took too long' }, { Connection: 'close' })
  } else {
    try {
      return new TextDecoder('utf-8', { fatal: true }).decode(received.body)
    } catch {
      sendJson(response, 400, { error: 'body must be valid UTF-8 JSON' })
    }
  }
  return null
}

// Answers a report that came too soon after others, with the seconds to wait.
function sendTooSoon(response, seconds, extraHeaders = {}) {
  sendJson(response, 429, { error: 'report received too soon' }, { 'Retry-After': String(seconds), ...extraHeaders })
}

// Stores a checked report of `size` bytes with its rates, at most one in half a second for each name.
async function storeReport(report, size, response, context) {
  const now = readClock(context.clock)
  const previous = context.lastReports.get(report.server)
  const sincePrevious = previous === undefined ? REPORT_MIN_INTERVAL_MS : now.getTime() - previous.arrivedAt
  if (previous?.pending || (sincePrevious >= 0 && sincePrevious < REPORT_MIN_INTERVAL_MS)) { // below 0: the clock was set back
    sendTooSoon(response, 1)
    return
  }
  const wait = context.reporters.waitOfName(report.server, size)
  if (wait) {
    sendTooSoon(response, wait)
    return
  }
  const timing = reportTiming(report, now)
  context.lastReports.set(report.server, { ...timing, pending: true })
  try {
    const seconds = reportWindowSeconds(previous, report, now)
    await context.store.recordReport(report.server, withReportRates(report, seconds), now)
    context.lastReports.set(report.server, timing)
  } catch (error) {
    if (previous === undefined) {
      context.lastReports.delete(report.server)
    } else {
      context.lastReports.set(report.server, previous)
    }
    throw error
  }
  sendEmpty(response, 204)
}

// Asks for the key before anything of the body is read, then reads and checks the report and that its key may use its name.
async function acceptReport(request, response, context) {
  const holder = context.reporters.holderOf(request)
  if (!holder) {
    context.note('key', `a report from ${senderOf(request, context.proxies).address} came with a key that no [server:<name>] of monitor.conf has`)
    sendJson(response, 403, { error: WRONG_KEY }, { Connection: 'close' })
    return
  }
  context.connections.prove(request)
  const wait = context.reporters.waitOf(holder)
  if (wait) {
    sendTooSoon(response, wait, { Connection: 'close' })
    return
  }
  const text = await readBodyText(request, response, REPORT_LIMIT_BYTES, context)
  const size = text === null ? REPORT_LIMIT_BYTES : Buffer.byteLength(text) // of a refused body, what it may have been
  context.reporters.countBytes(holder, size)
  if (text === null) {
    return
  }
  let report
  try {
    report = JSON.parse(text)
  } catch {
    sendJson(response, 400, { error: 'report body must be valid JSON' })
    return
  }
  const problem = reportValidationError(report)
  if (problem) {
    sendJson(response, 400, { error: problem })
  } else if (context.reporters.mayReportAs(holder, report.server)) {
    await storeReport(withExactDiskSizes(report), size, response, context)
  } else {
    sendJson(response, 403, { error: WRONG_KEY }) // the same whether the name is known
  }
}

// One cookie of the hub's own: never shown to a script, never sent by another site, and over HTTPS only where there is any.
function cookieText(name, value, path, seconds, secure) {
  return `${name}=${value}; HttpOnly; SameSite=Strict; Path=${path}; Max-Age=${seconds}${secure ? '; Secure' : ''}`
}

// Whether a request's cookies are for HTTPS only.
function isSecure(request, context) {
  return needsSecureCookie(request, { encrypted: context.encrypted, viaProxy: senderOf(request, context.proxies).viaProxy })
}

// Answers a login that was not let in and notes it: `done` is null, or how long to wait. The login that was tried is not
// said in the log, where a password typed into the wrong field would stay.
function refuseLogin(response, done, address, context) {
  if (!done) {
    context.note('login', `a wrong login or password from ${address}`)
    sendJson(response, 401, { error: 'Wrong login or password' })
    return
  }
  if (done.full) {
    context.note('full', `a login from ${address} was not looked at: too many wait for their password to be checked`)
  } else {
    context.note('waits', `a login from ${address} has to wait after too many wrong ones`)
  }
  sendJson(response, 429, { error: 'Too many tries' }, { 'Retry-After': String(done.wait) })
}

// Handles POST /login: a viewer's login and password as JSON, answered with a session cookie of the hub's own.
async function serveLogin(request, response, context) {
  if (!allowLogin(request, context.logins)) {
    sendJson(response, 403, { error: 'Login refused' }, { Connection: 'close' })
    return
  }
  const text = await readBodyText(request, response, LOGIN_LIMIT_BYTES, context)
  if (text === null) {
    return
  }
  let said
  try {
    said = JSON.parse(text)
  } catch {
    said = null
  }
  const { address } = senderOf(request, context.proxies)
  const secure = isSecure(request, context)
  const names = cookieNames(secure)
  const gone = new AbortController()
  response.on('close', () => gone.abort())
  const done = await context.logins.logIn(said?.login, said?.password, {
    address,
    browsers: cookiesOf(request, names.browser),
    signal: gone.signal,
    whenKnown: () => context.connections.prove(request),
  })
  if (!done?.token) {
    refuseLogin(response, done, address, context)
    return
  }
  context.connections.prove(request)
  context.say(`monitor: ${said.login} logged in from ${address}`)
  response.setHeader('Set-Cookie', [
    cookieText(names.session, done.token, '/', SESSION_HOURS * 3600, secure),
    cookieText(names.browser, done.browser, '/login', BROWSER_DAYS * 24 * 3600, secure),
  ])
  sendEmpty(response, 204)
}

// Handles POST /logout: the session ends here and in the browser.
function serveLogout(request, response, context) {
  if (request.method !== 'POST') {
    sendMethodNotAllowed(response, 'POST')
    return
  }
  const secure = isSecure(request, context)
  context.logins.logOut(request, secure)
  response.setHeader('Set-Cookie', cookieText(cookieNames(secure).session, '', '/', 0, secure))
  sendEmpty(response, 204)
}

// What whoever may not see the page is told: the page itself sends them to log in, anything else is refused.
function refusePage(request, response, path, context) {
  if (context.logins.any && request.method === 'GET' && path === '/') {
    response.writeHead(303, { Location: '/login' })
    response.end()
  } else {
    sendJson(response, context.logins.any ? 401 : 403, { error: 'Page access denied' })
  }
}

// Routes one guarded request and returns a safe error response if its asynchronous work throws.
async function routeRequest(request, response, context) {
  applySecurityHeaders(response)
  const target = splitRequestTarget(request.url ?? '/')
  if (target.path === '/report') {
    if (!allowReport(request)) {
      sendJson(response, 403, { error: 'Report access denied' }, { Connection: 'close' })
      return
    }
    if (request.method !== 'POST') {
      sendMethodNotAllowed(response, 'POST')
      return
    }
    await acceptReport(request, response, context)
    return
  }
  if (context.logins.any && target.path === '/login' && request.method === 'POST') {
    await serveLogin(request, response, context)
    return
  }
  if (context.logins.any && LOGIN_FILES.has(target.path)) {
    servePageFile(request, response, target.path, context.pageFiles)
    return
  }
  // review: that all answered before this may be seen without a login, and that every route after it is held by this session
  const session = pageSessionOf(request, context.logins, isSecure(request, context))
  if (session === null) {
    refusePage(request, response, target.path, context)
    return
  }
  context.connections.prove(request)
  if (target.path === '/logout') {
    serveLogout(request, response, context)
    return
  }
  if (target.path === '/api/overview') {
    if (request.method !== 'GET') {
      sendMethodNotAllowed(response, 'GET')
      return
    }
    await serveOverview(response, context)
    return
  }
  if (target.path === '/api/series') {
    if (request.method !== 'GET') {
      sendMethodNotAllowed(response, 'GET')
      return
    }
    await serveSeries(response, target.query, session, context)
    return
  }
  if (target.path.startsWith('/api/source/')) {
    await serveSourceDeletion(request, response, target.path, session, context)
    return
  }
  if (context.pageFiles.has(target.path)) {
    servePageFile(request, response, target.path, context.pageFiles)
    return
  }
  sendJson(response, 404, { error: 'Not found' })
}

// Creates the Node HTTP server bound later by the hub or by a test; every answer gets security headers. With `tls`
// ({ cert, key } as PEM) it is an HTTPS server. `reportKeys` maps every name that may report to its key; `logins` are the
// viewers' (logins.mjs); `proxies` are those whose word is taken (addresses.mjs). `timers`, `connectionLimits` and `say`,
// which writes a line of the log, are the hub's own unless a test gives others.
export function createMonitorHttpServer({
  store,
  clock = () => new Date(),
  silentAfterSeconds = DEFAULT_SILENT_AFTER_SECONDS,
  reportKeys = new Map(),
  logins,
  proxies = createProxyList(),
  tls = null,
  timers,
  connectionLimits,
  say = (line) => console.error(line),
}) {
  const nowMs = () => readClock(clock).getTime()
  const note = createNotes({ say, timers })
  const context = {
    store,
    clock,
    silentAfterSeconds,
    reporters: createReporters(reportKeys, { clock: nowMs, say }),
    logins,
    proxies,
    encrypted: Boolean(tls),
    timers,
    say,
    note,
    history: createHistorySlots(),
    lastReports: new Map(), // no more than the names of reportKeys
    pageFiles: loadFixedPageFiles(),
  }
  const answer = (request, response) => {
    if (!context.connections.mayAsk(request)) {
      return
    }
    routeRequest(request, response, context).catch((error) => {
      note('failed', `a request failed: ${error.message}`) // with the history database gone, every report does
      if (response.headersSent) {
        response.destroy()
      } else if (error instanceof SourceKindConflictError) {
        sendJson(response, 409, { error: error.message })
      } else {
        applySecurityHeaders(response)
        sendJson(response, 500, { error: 'Internal server error' })
      }
    })
  }
  const server = tls
    ? createSecureServer({ ...SERVER_TIMES, ...TLS_LIMITS, cert: tls.cert, key: tls.key }, answer)
    : createServer(SERVER_TIMES, answer)
  server.on('checkContinue', answer) // Node would ask for the body before anybody looked at the key
  context.connections = limitConnections(server, { proxies, encrypted: context.encrypted, limits: connectionLimits, clock: nowMs, note })
  return server
}
