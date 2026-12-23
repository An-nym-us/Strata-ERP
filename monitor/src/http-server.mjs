// Serves the fixed monitor page files, report intake and read/delete APIs with security headers and loopback guards.
import { readFileSync } from 'node:fs'
import { createServer } from 'node:http'
import { createServer as createSecureServer } from 'node:https'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

import { allowLogin, allowPage, allowReport, cameOverHttps, isForwarded } from './guard.mjs'
import { readRequestBody } from './http-body.mjs'
import { bearerKeyOf, keysMatch } from './keys.mjs'
import { SESSION_COOKIE, SESSION_HOURS } from './logins.mjs'
import { isValidSourceName } from './names.mjs'
import { REPORT_LIMIT_BYTES, reportValidationError } from './report.mjs'
import { SERIES_POINT_LIMIT, readSeriesParameters, thinEvenly } from './series.mjs'
import { SourceKindConflictError } from './storage.mjs'

export const REPORT_MIN_INTERVAL_MS = 2000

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

// Sends a JSON error or API object with the security headers already set on the response.
function sendJson(response, status, body, extraHeaders = {}) {
  const payload = Buffer.from(JSON.stringify(body))
  response.writeHead(status, {
    'Content-Type': 'application/json; charset=utf-8',
    'Content-Length': payload.length,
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

// Handles GET /api/series, validates the query and thins stored points before they leave the hub.
async function serveSeries(response, query, context) {
  let parameters
  try {
    parameters = readSeriesParameters(new URLSearchParams(query))
  } catch (error) {
    sendJson(response, 400, { error: error.message })
    return
  }
  const now = readClock(context.clock)
  const points = await context.store.listSeries({ ...parameters, now })
  sendJson(response, 200, {
    generated_at: now.toISOString(),
    ...parameters,
    points: thinEvenly(points, SERIES_POINT_LIMIT),
  })
}

// Handles DELETE /api/source/<name>, accepting only a valid decoded source name.
async function serveSourceDeletion(request, response, path, context) {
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
    sendEmpty(response, 204)
  } else {
    sendJson(response, 404, { error: 'Source not found' })
  }
}

// Parses the report JSON and enforces the per-server two-second limit before storing a valid report.
async function acceptReport(request, response, context) {
  const received = await readRequestBody(request, REPORT_LIMIT_BYTES)
  if (received.tooLarge) {
    sendJson(response, 400, { error: `report body must not exceed ${REPORT_LIMIT_BYTES} bytes` }, { Connection: 'close' })
    return
  }
  if (received.aborted) {
    response.destroy()
    return
  }
  let text
  try {
    text = new TextDecoder('utf-8', { fatal: true }).decode(received.body)
  } catch {
    sendJson(response, 400, { error: 'report body must be valid UTF-8 JSON' })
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
    return
  }
  if (!keysMatch(reportKeyOf(context.reportKeys, report.server), bearerKeyOf(request))) {
    sendJson(response, 403, { error: 'the report key is not the one of this server' }) // the same whether the name is known
    return
  }
  const now = readClock(context.clock)
  const previous = context.lastReports.get(report.server)
  if (previous !== undefined && now.getTime() - previous < REPORT_MIN_INTERVAL_MS) {
    sendJson(response, 429, { error: 'report received too soon' }, { 'Retry-After': '2' })
    return
  }
  await context.store.recordReport(report.server, report, now)
  context.lastReports.set(report.server, now.getTime())
  sendEmpty(response, 204)
}

// Handles POST /login: a viewer's login and password as JSON, answered with a session cookie of the hub's own.
async function serveLogin(request, response, context) {
  if (!allowLogin(request, context.logins)) {
    sendJson(response, 403, { error: 'Login refused' })
    return
  }
  const received = await readRequestBody(request, LOGIN_LIMIT_BYTES)
  if (received.tooLarge || received.aborted) {
    sendJson(response, 400, { error: 'Login too long' }, { Connection: 'close' })
    return
  }
  let said
  try {
    said = JSON.parse(received.body.toString('utf8'))
  } catch {
    said = null
  }
  // Behind a proxy every browser has the proxy's address: wrong tries then count against the login alone, so that one
  // guesser does not lock every viewer out (S34).
  const address = isForwarded(request) ? null : (request.socket?.remoteAddress ?? '')
  const done = context.logins.logIn(said?.login, said?.password, address)
  if (done?.wait) {
    sendJson(response, 429, { error: 'Too many tries' }, { 'Retry-After': '60' })
  } else if (!done) {
    sendJson(response, 401, { error: 'Wrong login or password' })
  } else {
    const secure = context.secure || cameOverHttps(request) ? '; Secure' : ''
    response.setHeader('Set-Cookie', `${SESSION_COOKIE}=${done.token}; HttpOnly; SameSite=Strict; Path=/; Max-Age=${SESSION_HOURS * 3600}${secure}`)
    sendEmpty(response, 204)
  }
}

// Handles POST /logout: the session ends here and in the browser.
function serveLogout(request, response, context) {
  context.logins?.logOut(request)
  response.setHeader('Set-Cookie', `${SESSION_COOKIE}=; HttpOnly; SameSite=Strict; Path=/; Max-Age=0${context.secure ? '; Secure' : ''}`)
  sendEmpty(response, 204)
}

// What whoever may not see the page is told: the page itself sends them to log in, anything else is refused.
function refusePage(request, response, path, context) {
  if (context.logins?.any && request.method === 'GET' && path === '/') {
    response.writeHead(303, { Location: '/login' })
    response.end()
  } else {
    sendJson(response, context.logins?.any ? 401 : 403, { error: 'Page access denied' })
  }
}

// Routes one guarded request and returns a safe error response if its asynchronous work throws.
async function routeRequest(request, response, context) {
  applySecurityHeaders(response)
  const target = splitRequestTarget(request.url ?? '/')
  if (target.path === '/report') {
    if (!allowReport(request)) {
      sendJson(response, 403, { error: 'Report access denied' })
      return
    }
    if (request.method !== 'POST') {
      sendMethodNotAllowed(response, 'POST')
      return
    }
    await acceptReport(request, response, context)
    return
  }
  if (context.logins?.any && target.path === '/login' && request.method === 'POST') {
    await serveLogin(request, response, context)
    return
  }
  if (context.logins?.any && LOGIN_FILES.has(target.path)) {
    servePageFile(request, response, target.path, context.pageFiles)
    return
  }
  if (!allowPage(request, context.logins)) {
    refusePage(request, response, target.path, context)
    return
  }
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
    await serveSeries(response, target.query, context)
    return
  }
  if (target.path.startsWith('/api/source/')) {
    await serveSourceDeletion(request, response, target.path, context)
    return
  }
  const pageFile = context.pageFiles.get(target.path)
  const onlyForLogins = target.path === '/login' || target.path === '/login.js'
  if (pageFile && (context.logins?.any || !onlyForLogins)) {
    servePageFile(request, response, target.path, context.pageFiles)
    return
  }
  sendJson(response, 404, { error: 'Not found' })
}

// Creates the Node HTTP server bound later by the hub or by a test; every answer gets security headers.
// The key a report under `name` is checked with: its server's own, or for `<server>.<database>`, the name a Strata behind
// its front door reports each database under, the key of the longest server name before the dot. Whoever holds a server's
// key may report for its databases; a watch's name is refused where it is stored (SourceKindConflictError).
export function reportKeyOf(reportKeys, name) {
  if (reportKeys.has(name)) {
    return reportKeys.get(name)
  }
  let owner
  for (const server of reportKeys.keys()) {
    if (name.length > server.length + 1 && name.startsWith(`${server}.`) && (owner === undefined || server.length > owner.length)) {
      owner = server
    }
  }
  return owner === undefined ? undefined : reportKeys.get(owner)
}

// With `tls` ({ cert, key } as PEM) it is an HTTPS server. `reportKeys` maps a server's name to its key; `logins` are the
// viewers' (logins.mjs), or none for a page of this computer only.
export function createMonitorHttpServer({ store, clock = () => new Date(), silentAfterSeconds = 30, reportKeys = new Map(), logins = null, tls = null }) {
  const context = {
    store,
    clock,
    silentAfterSeconds,
    reportKeys,
    logins,
    secure: Boolean(tls),
    lastReports: new Map(),
    pageFiles: loadFixedPageFiles(),
  }
  const answer = (request, response) => {
    routeRequest(request, response, context).catch((error) => {
      console.error(`monitor: request failed: ${error.message}`)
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
  return tls ? createSecureServer({ cert: tls.cert, key: tls.key, minVersion: 'TLSv1.2' }, answer) : createServer(answer)
}
