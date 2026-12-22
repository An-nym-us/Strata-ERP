// Walks every screen of the web client in a real browser, as each kind of user. Run by `check.mjs --all`.
//
//   node tools/journeys/screens.mjs <folder with strata and apps/>   [--show <folder>: a picture of every screen]
//     [--only <words>: these journeys of the administrator]   [--actions <words>: and then only these screens of theirs]
//     [--throw-in <journey>: it fails on purpose, to see the walk go on]
//
// It starts a server of its own (on the database STRATA_TEST_POSTGRES names, in a schema it makes and removes again; the shipped
// apps, users it makes) and a Chrome or Edge
// without a window, on a profile folder of its own. Where to go comes from the server and the pages: every menu
// each user is sent, and every link button of every Settings section, so a new screen is walked the day its
// menu or its link is there. On each: every way it can be
// shown is tried (list, board, calendar, Gantt, chart, pivot) with each scale or shape it offers; in the
// list every filter and grouping is tried, the first record and a new one open, every tab is shown. A script
// error, an answer of the server that is a refusal, or a screen that says something went wrong, fails it.
// Besides that, what a person does most is done once by hand, as it were: log in and choose a password
// here, the other ways to log in in tools/journeys/login-journeys.mjs, the rest in tools/journeys/journeys.mjs.
import { spawn, spawnSync } from 'node:child_process'
import { randomBytes } from 'node:crypto'
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { createServer } from 'node:net'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

import { chosenBy, valueInCode } from '../lib.mjs'
import { actionsOf, journeys, ordinaryJourneys, turnOnCompanies } from './journeys.mjs'
import { loginJourney } from './login-journeys.mjs'

const root = join(fileURLToPath(import.meta.url), '..', '..', '..')
const built = process.argv[2]
const wordsAfter = (option) => process.argv[process.argv.indexOf(option) + 1]
const only = process.argv.includes('--only') // these journeys of the administrator, and nothing else
const someActions = process.argv.includes('--actions') // with --only: these screens are walked after the journeys
const pictures = process.argv.includes('--show') ? process.argv[process.argv.indexOf('--show') + 1] : ''
// That journey throws on purpose when it is done, its session ended first: the walk must go on with the next.
const throwIn = process.argv.includes('--throw-in') && process.argv[process.argv.indexOf('--throw-in') + 1]
const browsers = [
  process.env.STRATA_BROWSER,
  ...['ProgramFiles', 'ProgramFiles(x86)', 'LOCALAPPDATA'].flatMap((folder) => (process.env[folder] ? [join(process.env[folder], 'Google/Chrome/Application/chrome.exe'), join(process.env[folder], 'Microsoft/Edge/Application/msedge.exe')] : [])),
  '/usr/bin/google-chrome',
  '/usr/bin/chromium',
]
const browser = browsers.find((path) => path && existsSync(path))
if (!browser) {
  console.log('skipped: no Chrome or Edge was found (set STRATA_BROWSER)')
  process.exit(0)
}

const database = process.env.STRATA_TEST_POSTGRES
if (!database) {
  console.log('skipped: a server needs a PostgreSQL database (set STRATA_TEST_POSTGRES)')
  process.exit(0)
}

const problems = []
let visited = 0
const running = []
const wait = (ms) => new Promise((done) => setTimeout(done, ms))
// What is to come is waited for without hurry: on a busy computer a screen may take long (a 15 s wait stopped a walk
// at the screen to choose a password, 2026-12-16, beside two checks). Only what nothing brings is given a short wait.
async function until(what, ask, most = 120000) {
  const began = Date.now()
  for (;;) {
    const got = await ask()
    if (got) {
      return got
    }
    if (Date.now() - began > most) {
      throw new Error(`waited ${most / 1000} s for ${what}`)
    }
    await wait(25)
  }
}
const freePort = () =>
  new Promise((done) => {
    const server = createServer().listen(0, '127.0.0.1', () => {
      const { port } = server.address()
      server.close(() => done(port))
    })
  })

const profile = mkdtempSync(join(tmpdir(), 'strata-screens-')) // of the browser, with the files people add in it

// ---- the server, and the users who walk ----
const port = await freePort()
const site = `http://localhost:${port}` // by name: passkeys are made for names only
const secret = () => randomBytes(12).toString('hex') // made for this run, kept nowhere
const program = (name) => join(built, process.platform === 'win32' ? `${name}.exe` : name)
// Its records are in a schema named as the tests' own are, of a run of its own (letters and digits, twenty at the most), whose
// lock it holds while it walks: a sweep before a run of tests leaves it until then, and --clean removes it after.
const run = `walk${process.pid.toString(36)}x${Date.now().toString(36)}`
// The environment for the server: PostgreSQL's libraries (libpq) on the path when STRATA_PG_ROOT names them, as tools/test.ps1 does.
function withPostgresOnPath() {
  const pgRoot = process.env.STRATA_PG_ROOT
  return pgRoot ? { ...process.env, PATH: `${join(pgRoot, 'bin')}${process.platform === 'win32' ? ';' : ':'}${process.env.PATH}` } : process.env
}
const holder = spawn(program('strata_tests'), ['--hold-run'], { cwd: built, stdio: ['pipe', 'pipe', 'inherit'], env: { ...withPostgresOnPath(), STRATA_TEST_RUN: run } })
running.push(holder)
await new Promise((held, failed) => {
  holder.stdout.on('data', (piece) => String(piece).includes('held') && held())
  holder.on('close', (code) => failed(new Error(`the walk's run could not be held (exit ${code})`)))
})
const server = spawn(program('strata'), ['serve', join(built, 'apps'), '--db', `postgres[strata_test_${run}_t0_0_walk]:${database}`, '--secrets', join(profile, 'secrets'), '--install', 'contacts,sale,loyalty,project_demo,helpdesk', '--client', join(root, 'client', 'dist'), '--files', join(profile, 'files'), '--port', String(port)], { cwd: built, stdio: ['ignore', 'ignore', 'pipe'], env: withPostgresOnPath() })
running.push(server)
// What the server says goes on to whoever watches, and its last lines into the walk's FAIL: a check that keeps only the FAIL lines
// (tools/check.mjs --all) would otherwise say that the server stopped, and never why ("There is no index.html in ...").
const serverSaid = []
server.stderr.on('data', (piece) => {
  process.stderr.write(piece)
  serverSaid.push(...String(piece).split(/\r?\n/).filter((line) => line.trim()))
  serverSaid.splice(0, Math.max(0, serverSaid.length - 12))
})
const lastWords = () => (serverSaid.length ? `; the server's last lines: ${serverSaid.join(' | ')}` : '; the server said nothing')

// A request as a program makes it, with the session cookie in `who`.
async function ask(who, path, body) {
  const answer = await fetch(`${site}/api${path}`, { method: body ? 'POST' : 'GET', headers: { 'Content-Type': 'application/json', Cookie: who.cookie || '' }, body: body && JSON.stringify(body) })
  const cookies = answer.headers.getSetCookie().map((one) => one.split(';')[0]).filter((one) => one.startsWith('session_id='))
  if (cookies.length) {
    who.cookie = cookies[0]
  }
  const data = await answer.json()
  if (!answer.ok) {
    throw new Error(`${path}: ${answer.status} ${JSON.stringify(data)}`)
  }
  return data
}

// ---- the browser, over its debugging protocol ----
async function openBrowser() {
  // Without its protection against floods: past 200 address changes in 10 seconds, more than a person makes and fewer than this
  // walk does, the browser drops the next ones without a word, and the walk looks at the screen it was on before.
  running.push(spawn(browser, ['--headless=new', '--remote-debugging-port=0', `--user-data-dir=${profile}`, '--no-first-run', '--no-default-browser-check', '--disable-extensions', '--disable-background-networking', '--disable-sync', '--disable-component-update', '--disable-ipc-flooding-protection', '--window-size=1400,900', 'about:blank'], { stdio: 'ignore' }))
  const told = await until('the browser', () => {
    const file = join(profile, 'DevToolsActivePort')
    const lines = existsSync(file) ? readFileSync(file, 'utf8').split('\n') : []
    return lines.length > 1 && lines
  })
  const socket = new WebSocket(`ws://127.0.0.1:${told[0]}${told[1].trim()}`)
  await new Promise((done, fail) => {
    socket.onopen = done
    socket.onerror = () => fail(new Error('the browser does not answer'))
  })
  const open = new Map()
  const listeners = []
  let next = 1
  socket.onmessage = ({ data }) => {
    const said = JSON.parse(data)
    if (said.id) {
      const { done, fail } = open.get(said.id)
      open.delete(said.id)
      said.error ? fail(new Error(said.error.message)) : done(said.result)
    } else {
      listeners.forEach((listen) => listen(said))
    }
  }
  const send = (method, params = {}, sessionId) =>
    new Promise((done, fail) => {
      open.set(next, { done, fail })
      socket.send(JSON.stringify({ id: next, method, params, sessionId }))
      next += 1
    })
  return { send, listen: (listener) => listeners.push(listener) }
}

// Keeps the last moves of a page's address, and who made them: the router (push, replace, go) or the address itself; and
// whether it said that something was saved since the last press.
const KEEP_MOVES = `(() => {
  window.walkedMoves = []
  const note = (how, where) => window.walkedMoves.push(Math.round(performance.now()) + ' ' + how + ' ' + where) > 14 && window.walkedMoves.shift()
  for (const how of ['pushState', 'replaceState', 'go']) {
    const real = history[how]
    history[how] = function (...given) { note(how, how === 'go' ? given[0] : given[2]); return real.apply(this, given) }
  }
  addEventListener('popstate', () => note('came to', location.hash), true)
  performance.setResourceTimingBufferSize(100000)
  // That something was saved is said for a moment only: on a busy computer it is over before anybody looks, so it is noted.
  window.walkedSaved = false
  new MutationObserver(() => (window.walkedSaved ||= !!document.querySelector('.saved-tick'))).observe(document, { childList: true, subtree: true })
})()`
// Where a page stands when something is missing on it: its address, what was asked of the server last, and its words.
const SHOWN = `location.hash + ' at ' + Math.round(performance.now()) + ' moved ' + window.walkedMoves.join(', ') + '; asked ' + performance.getEntriesByType('resource').slice(-5).map((one) => new URL(one.name).pathname + ' ' + Math.round(one.duration) + ' ms, ' + Math.round(performance.now() - one.startTime) + ' ms ago').join('; ') + ' shows ' + (document.querySelector('.question, .page, .form-page') || document.body).innerText.replace(/\\s+/g, ' ').slice(0, 200)`

// A page with cookies of its own, for one user. What goes wrong on it lands in `problems`.
async function newPage(chrome, name) {
  const { browserContextId } = await chrome.send('Target.createBrowserContext')
  const { targetId } = await chrome.send('Target.createTarget', { url: 'about:blank', browserContextId })
  const { sessionId } = await chrome.send('Target.attachToTarget', { targetId, flatten: true })
  const send = (method, params) => chrome.send(method, params, sessionId)
  const page = { name, where: 'the first screen', expected: () => false }
  const wrong = (text) => problems.push(`${name}, ${page.where}: ${text}`.slice(0, 2400))
  chrome.listen(({ method, params, sessionId: from }) => {
    if (from !== sessionId) {
      return
    }
    if (method === 'Runtime.exceptionThrown') {
      wrong(`a script stopped: ${params.exceptionDetails.exception?.description || params.exceptionDetails.text}`)
    } else if (method === 'Runtime.consoleAPICalled' && /^(error|warning|assert)$/.test(params.type)) {
      wrong(`the console says: ${params.args.map((one) => one.value ?? one.description).join(' ')}`)
    } else if (method === 'Network.responseReceived' && params.response.status >= 400 && !page.expected(params.response)) {
      wrong(`${params.response.url.replace(site, '')} answered ${params.response.status}`)
    }
  })
  await send('Runtime.enable')
  await send('Network.enable')
  await send('Page.enable')
  await send('Page.addScriptToEvaluateOnNewDocument', { source: KEEP_MOVES })
  const run = async (expression) => {
    const { result, exceptionDetails } = await send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true })
    if (exceptionDetails) {
      throw new Error(`${exceptionDetails.exception?.description || exceptionDetails.text} in ${expression.slice(0, 120)}`)
    }
    return result.value
  }
  // Until the screen is drawn and no answer is awaited, twice in a row: one answer can ask for the next.
  const settle = async () => {
    const still = () => run(`!!document.querySelector('#app')?.children.length && !document.querySelector('.bar-progress') && ![...document.querySelectorAll('.empty')].some((one) => /^Cooking/.test(one.textContent.trim()))`)
    await until(`${page.where} to be drawn`, async () => (await still()) && (await wait(40), await still()))
  }
  const count = (selector) => run(`document.querySelectorAll(${valueInCode(selector)}).length`)
  const click = async (selector, at = 0) => {
    await run(`window.walkedSaved = false; document.querySelectorAll(${valueInCode(selector)})[${at}].click()`)
    await settle()
  }
  // A key pressed where the cursor is, as the keyboard does it.
  const press = async (key) => {
    const code = { Enter: 13, Tab: 9, Escape: 27 }[key]
    await run('window.walkedSaved = false')
    for (const type of ['keyDown', 'keyUp']) {
      await send('Input.dispatchKeyEvent', { type, key, code: key, windowsVirtualKeyCode: code, ...(key === 'Enter' && type === 'keyDown' ? { text: '\r' } : {}) })
    }
    await settle()
  }
  const type = (selector, text) =>
    run(`(() => { const field = document.querySelector(${valueInCode(selector)}); field.focus(); field.value = ${valueInCode(text)}; field.dispatchEvent(new Event('input', { bubbles: true })); field.dispatchEvent(new Event('change', { bubbles: true })) })()`)
  // What a screen says when something went wrong.
  const look = async (needs) => {
    visited += 1
    const said = await run(`[...document.querySelectorAll('.message.error, .page > .empty .empty-title, .form-page .empty-title, .entry-problem')].map((one) => one.textContent.trim()).join(' | ')`)
    if (said) {
      wrong(`the screen says "${said}"`)
    }
    // A busy computer may show "Cooking..." once more after it stood still: what does not come in half a minute is missing.
    const there = () => (needs === '.saved-tick' ? run(`window.walkedSaved || !!document.querySelector('.saved-tick')`) : count(needs))
    if (needs && !(await until(needs, there, 30000).catch(() => 0))) {
      wrong(`there is no ${needs} on it; ${await run(SHOWN)}`)
    }
    if (pictures) {
      const { data } = await send('Page.captureScreenshot', { format: 'png' })
      writeFileSync(join(pictures, `${String(visited).padStart(3, '0')} ${`${name} ${page.where}`.replace(/[^\w ]+/g, '-')}.png`), Buffer.from(data, 'base64'))
    }
  }
  const go = async (hash) => {
    await run(`location.hash = ${valueInCode(hash)}`)
    await wait(30)
    await settle()
  }
  const reload = async () => {
    await send('Page.reload')
    await wait(200)
    await settle()
  }
  return Object.assign(page, { send, run, settle, count, click, press, type, look, go, reload, wrong })
}

// The journeys, one after the other: one that throws is a failure, and the next starts from a clean page (433). One that
// relies on what an earlier one left is not run when that one failed. What ran, failed or was never reached is counted.
const journeyCount = { planned: 0, ran: 0, failed: 0, left: [] }
const reliesOn = { seeProducts: 'seeUnits' } // the products' form shows units of measure only once seeUnits turned them on
async function runJourneys(list, given, person) {
  const failed = new Set()
  for (const journey of list) {
    if (failed.has(reliesOn[journey.name])) {
      journeyCount.left.push(`${journey.name} (it relies on ${reliesOn[journey.name]}, which failed)`)
      continue
    }
    journeyCount.ran += 1
    try {
      await journey(given)
      if (throwIn === journey.name) {
        await given.page.run(`fetch('/api/session/logout', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: '{}' })`)
        throw new Error('thrown on purpose (--throw-in)')
      }
    } catch (stopped) {
      journeyCount.failed += 1
      failed.add(journey.name)
      const shown = await given.page.run(SHOWN).catch(() => 'nothing that can be read')
      problems.push(`${person.name}, journey ${journey.name}, ${given.page.where}: it stopped: ${stopped.message}; the page: ${shown}`.slice(0, 2400))
      await cleanPage(given.page, person)
    }
  }
}

// After a journey that stopped: the site loaded anew (no dialog or half-typed form is left), logged in again when the
// session went with it, at home.
async function cleanPage(page, person) {
  page.where = 'home again after a journey that stopped'
  page.expected = (answer) => answer.status === 401 && answer.url.endsWith('/api/session') // the session may have gone
  await page.run('window.walkedLeaving = true').catch(() => {}) // gone with the old document, whose home is not the new one's
  await page.send('Page.navigate', { url: `${site}/` })
  const shown = `!window.walkedLeaving && !!document.querySelector('.home, input[name=login]')`
  await until('the home or login screen', () => page.run(shown).catch(() => false)) // between two documents there is none to ask
  page.expected = () => false
  if (await page.count('input[name=login]')) {
    await logIn(page, person.login, person.chosen)
    await until('home', () => page.count('.home'))
  }
}

const journeysSaid = () =>
  journeyCount.planned
    ? `journeys: ${journeyCount.ran} ran, ${journeyCount.failed} failed, ${journeyCount.planned - journeyCount.ran} never reached${journeyCount.left.length ? ` (${journeyCount.left.join('; ')})` : ''}`
    : 'journeys: the walk stopped before the first'

// Logs in on the screen itself.
async function logIn(page, login, password) {
  page.expected = (answer) => answer.status === 401 && answer.url.endsWith('/api/session') // nobody is logged in yet
  await page.send('Page.navigate', { url: `${site}/` })
  await until('the login screen', () => page.count('input[name=login]'))
  page.expected = () => false
  await page.type('input[name=login]', login)
  await page.type('input[name=password]', password)
  await page.click('.entry-go')
}

// A settings screen: each app's page of it.
async function settingsPage(page) {
  const { where } = page
  await page.look('.setting')
  if ((await page.count('.settings-app')) === 0) {
    await walkSettingsLinks(page, where)
    return
  }
  for (let at = 0; at < (await page.count('.settings-app')); at += 1) {
    page.where = `${where}, page ${at + 1}`
    await page.click('.settings-app', at)
    await page.look('.setting')
    await walkSettingsLinks(page, page.where)
  }
}

// Every link button of the Settings section on screen opens a screen: each is pressed, its screen walked as a
// menu's is, and Settings comes back for the next.
async function walkSettingsLinks(page, where) {
  const links = '.settings-section .setting-fields > .btn.link'
  for (let at = 0; at < (await page.count(links)); at += 1) {
    const before = await page.run('location.hash')
    const label = await page.run(`document.querySelectorAll(${valueInCode(links)})[${at}].textContent.replace(/^→\\s*/, '').trim()`)
    page.where = `${where}, link ${label}`
    await page.click(links, at)
    const found = /^#\/a\/([^/?#]+)/.exec(await page.run('location.hash'))
    if (!found) {
      page.wrong(`the link "${label}" did not open an action: ${await page.run(SHOWN)}`)
      await page.go(before)
      await page.look('.setting')
      continue
    }
    await walkAction(page, { id: found[1], way: page.where, fromSettings: true })
    page.where = where
    await page.go(before)
    await page.look('.setting')
  }
}

// Every way an action can be shown, and in each the buttons that change how: a calendar's scales, a chart's shapes.
const SHEET = '.sheet-table, .board, .chart-sheet, .time-sheet'
async function eachView(page) {
  const { where } = page
  const views = '.cp-right .kinds .kind'
  for (let at = 0; at < (await page.count(views)); at += 1) {
    const named = await page.run(`document.querySelectorAll('${views}')[${at}].title`)
    page.where = `${where}, as ${named}`
    await page.click(views, at)
    await page.look(SHEET)
    const inside = '.time-bar .kind.word, .chart-bar .kind'
    for (let one = 0; one < (await page.count(inside)); one += 1) {
      page.where = `${where}, as ${named}, button ${one + 1}`
      await page.click(inside, one)
      await page.look(SHEET)
    }
  }
}

async function walk(page, menus) {
  page.where = 'home'
  await page.go('/')
  await page.look(menus.length ? '.home-app' : '.empty')
  // The background's panel, and each kind of background behind it; then saved as the company has it.
  await page.click('.home-edit')
  await page.look('.home-look')
  const kinds = '.home-look-kinds .chip'
  for (let at = 0; at < (await page.count(kinds)); at += 1) {
    page.where = `home, background ${at + 1}`
    await page.click(kinds, at)
    await page.look('.home-look')
  }
  // Kept as the company has it: the panel closes with no word of a problem.
  page.where = 'home, background as the company has it, saved'
  if ((await page.count(kinds)) === 0) {
    await page.click('.home-look-buttons .btn') // the company shows everyone the same: nothing to choose
  } else {
    await page.click(kinds, 0)
    await page.click('.home-look-buttons .btn.primary')
  }
  await until('the panel to close once saved', async () => (await page.count('.home-look')) === 0)
  await page.look(menus.length ? '.home-app' : '.empty')
  page.where = 'my account'
  await page.go('/account')
  await page.look()
  page.where = 'preferences'
  await page.go('/preferences')
  await settingsPage(page)
  await walkActions(page, menus)
}

// Every screen a menu leads to, in every way it can be shown.
async function walkActions(page, menus) {
  const actions = [...new Map(actionsOf(menus).map((one) => [one.id, one])).values()]
  const ways = actions.map((one) => one.way)
  const wanted = new Set(someActions ? chosenBy(wordsAfter('--actions'), ways) : ways)
  for (const action of actions.filter((one) => wanted.has(one.way))) {
    await walkAction(page, action)
  }
}

// One screen an action opens, in every way it can be shown: each view, the list with its search, a record and a
// new record with their tabs.
async function walkAction(page, action) {
  page.where = action.way
  await page.go(`/a/${action.id}`)
  if (await page.count('.settings-page')) {
    if (!action.fromSettings) { // a Settings link that opens Settings again is not walked twice, nor without end
      await settingsPage(page)
    }
    return
  }
  await page.look(SHEET)
  await eachView(page)
  page.where = action.way
  await page.go(`/a/${action.id}?v=list`)
  await page.look(SHEET)
  // Each filter and grouping on, looked at, and off again.
  if (await page.count('.search-toggle')) {
    await page.click('.search-toggle')
    // Each filter, grouping and kept search in turn; the buttons that open a form of their own are walked in customFilter.
    const choice = '.sp-item:not(.sp-add)'
    for (let at = 0; at < (await page.count(choice)); at += 1) {
      page.where = `${action.way}, choice ${at + 1} of its search`
      await page.click(choice, at)
      await page.look(SHEET)
      if (await page.count('.group-row')) {
        await page.click('.group-row')
        await page.look()
      }
      if (!(await page.count('.search-panel'))) {
        await page.click('.search-toggle')
      }
      await page.click(choice, at)
    }
    await page.click('.search-backdrop')
  }
  for (const [what, button] of [
    ['a record', '.record-row'],
    ['a new record', '.list-page .cp-left .btn.primary, .board-page .cp-left .btn.primary'],
  ]) {
    page.where = action.way
    await page.go(`/a/${action.id}?v=list`)
    if (!(await page.count(button))) {
      continue
    }
    page.where = `${action.way}, ${what}`
    await page.click(button)
    if (await page.count('.row-editing')) { // a list that is typed in where it stands
      await page.look()
      await page.click('.row-acts .btn:not(.primary)')
      continue
    }
    await page.look('.form-body')
    for (let at = 0; at < (await page.count('.tabs .tab')); at += 1) {
      page.where = `${action.way}, ${what}, tab ${at + 1}`
      await page.click('.tabs .tab', at)
      await page.look('.tab-page')
    }
  }
}

let failure = ''
try {
  if (pictures) {
    mkdirSync(pictures, { recursive: true })
  }
  await until('the server', () => {
    if (server.exitCode !== null) {
      throw new Error(`the server stopped before it answered (exit ${server.exitCode})`) // nothing comes from a server that is gone
    }
    return fetch(`${site}/api/session`).then(() => true, () => false)
  })
  const chrome = await openBrowser()

  // The administrator's first login, on the screens made for it.
  const admin = await newPage(chrome, 'admin')
  const own = secret()
  await logIn(admin, 'admin', 'admin')
  admin.where = 'choosing the first password'
  await until('the password screen', () => admin.count('input[name=new]'))
  await admin.look('input[name=again]')
  if (await admin.count('input[name=old]')) {
    problems.push('the first login asks for the password that was typed a moment ago')
  }
  if (!(await admin.count('input[name=new]:focus'))) {
    problems.push('the new password cannot be typed at once: the cursor is not in its field')
  }
  await admin.type('input[name=new]', own)
  await admin.type('input[name=again]', own)
  await admin.click('.entry-go')
  await until('home', () => admin.count('.home'))

  // One user per kind: each role that is shipped alone, and one with none beyond being an employee.
  const boss = {}
  await ask(boss, '/session/login', { login: 'admin', password: own })
  const roles = (await ask(boss, '/models/res.groups/search', { fields: ['full_name'] })).records
  const employee = roles.find((role) => role.full_name === 'Internal User').id // a role such as Export only adds to this one
  const people = [{ name: 'admin', page: admin, who: boss, login: 'admin', chosen: own }]
  for (const role of roles) {
    const login = role.full_name.toLowerCase().replace(/[^a-z]+/g, '.')
    const first = secret()
    const chosen = secret()
    const { id } = await ask(boss, '/models/res.users/create', { values: { name: role.full_name, login, group_ids: [...new Set([employee, role.id])] } })
    await ask(boss, '/session/password/give', { id, new: first, password: own })
    const who = {}
    await ask(who, '/session/login', { login, password: first })
    await ask(who, '/session/password', { new: chosen })
    const page = await newPage(chrome, role.full_name)
    await logIn(page, login, chosen)
    people.push({ name: role.full_name, page, who, login, chosen, id })
  }
  const names = journeys.map((one) => one.name)
  const wanted = new Set(only ? chosenBy(wordsAfter('--only'), names) : names)
  const adminJourneys = journeys.filter((one) => wanted.has(one.name))
  const ordinaryOf = (page) => (/^Project . User/.test(page.name) ? ordinaryJourneys : [])
  journeyCount.planned = adminJourneys.length + (only ? 0 : people.slice(1).reduce((sum, one) => sum + ordinaryOf(one.page).length, 0) + 1) // and the login journey
  for (const person of people) {
    const { page, who } = person
    const { menus } = { menus: await ask(who, '/menus') }
    if (page === admin) {
      await runJourneys(adminJourneys, { page, menus, boss: who, ask, until, wait, people, newPage: (name) => newPage(chrome, name), logIn, secret, own }, person)
      if (only) {
        if (someActions) {
          await walkActions(page, menus)
        }
        break
      }
    } else {
      await page.reload() // what was switched on since they logged in
      await runJourneys(ordinaryOf(page), { page, menus, boss: who, ask, until, wait }, person)
    }
    await walk(page, menus)
    if (page === admin) {
      await turnOnCompanies({ page, menus, boss: who, ask, until, wait })
      await walk(page, menus) // again, with all that the switches show
    }
  }
  const last = people.at(-1)
  if (!only) {
    const makeLink = () => ask(boss, '/session/password/link', { id: last.id, password: own })
    await runJourneys([Object.defineProperty((given) => loginJourney({ ...given, login: last.login, password: last.chosen, makeLink }), 'name', { value: 'loginJourney' })], { page: last.page, until }, last)
  }
  if (visited < 40 && !only) {
    problems.push(`only ${visited} screens were seen: the walk does not get around`)
  }
  console.log(`${people.length} users, ${visited} screens, ${journeysSaid()}; ${problems.length} failed`)
} catch (stopped) {
  failure = `${stopped.message}${lastWords()}\n${stopped.stack || ''}`
} finally {
  running.reverse().forEach((child) => child.kill())
  await wait(500)
  const cleaned = spawnSync(program('strata_tests'), ['--clean', run], { cwd: built, encoding: 'utf8', env: withPostgresOnPath() })
  if (cleaned.status !== 0) {
    problems.push(`what the walk made stays in the database (--clean ended with ${cleaned.status}): ${`${cleaned.stdout}${cleaned.stderr}`.trim().split(/\r?\n/).join(' | ')}`)
  }
  try {
    rmSync(profile, { recursive: true, force: true, maxRetries: 10, retryDelay: 200 })
  } catch {
    // the browser still holds a file: the system's temporary folder is cleared by the system
  }
}
new Set(problems).forEach((one) => console.log(`  FAIL ${one}`))
if (failure) {
  console.log(`  FAIL the walk stopped (${journeysSaid()}): ${failure}`)
}
process.exit(problems.length || failure ? 1 : 0)
