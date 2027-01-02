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
import { existsSync, mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

import { inTurn, untilGiven } from '../../client/src/shared/in-turn.js'
import { chosenBy, firstLoginCode, valueInCode } from '../lib.mjs'
import { actionsOf, everybodysJourneys, journeys, ordinaryJourneys, turnOnCompanies } from './journeys.mjs'
import { loginJourney } from './login-journeys.mjs'
import { freePort, mailboxPort, officePort } from './mail-journeys.mjs'
import { openLine } from './browser-line.mjs'
import { whatStands } from './standing.mjs'

const root = join(fileURLToPath(import.meta.url), '..', '..', '..')
const [, , built] = process.argv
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
const wait = (ms) => new Promise((done) => {
  setTimeout(done, ms)
})
// What is to come is waited for without hurry: on a busy computer a screen may take long (a 15 s wait stopped a walk
// at the screen to choose a password, 2026-12-16, beside two checks). Only what nothing brings is given a short wait.
function until(what, look, most = 120000) {
  const began = Date.now()
  return untilGiven(async () => {
    const got = await look()
    if (got) {
      return got
    }
    if (Date.now() - began > most) {
      throw new Error(`waited ${most / 1000} s for ${what}`)
    }
    return wait(25)
  })
}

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
const settings = join(profile, 'strata.conf')
writeFileSync(settings, `[options]\nmail_inside_addresses = 127.0.0.1:${officePort}, 127.0.0.1:${mailboxPort}\n`)
const holder = spawn(program('strata_tests'), ['--hold-run'], { cwd: built, stdio: ['pipe', 'pipe', 'inherit'], env: { ...withPostgresOnPath(), STRATA_TEST_RUN: run } })
running.push(holder)
await new Promise((held, failed) => {
  holder.stdout.on('data', (piece) => String(piece).includes('held') && held())
  holder.on('close', (code) => failed(new Error(`the walk's run could not be held (exit ${code})`)))
})
const server = spawn(program('strata'), ['serve', join(built, 'apps'), '--config', settings, '--apps-trust-folder', '--allow-unsafe-start', '--db', `postgres[strata_test_${run}_t0_0_walk]:${database}`, '--secrets', join(profile, 'secrets'), '--install', 'contacts,sale,loyalty,project_demo,helpdesk,stock,purchase,purchase_requisition,studio,website', '--client', join(root, 'client', 'dist'), '--files', join(profile, 'files'), '--port', String(port)], { cwd: built, stdio: ['ignore', 'pipe', 'pipe'], env: withPostgresOnPath() })
running.push(server)
let onItsConsole = '' // the code of the first login is there
server.stdout.on('data', (text) => {
  onItsConsole += text
})
// What the server says goes on to whoever watches, and its last lines into the walk's FAIL: a check that keeps only the FAIL lines
// (tools/check.mjs --all) would otherwise say that the server stopped, and never why ("There is no index.html in ...").
const serverSaid = []
server.stderr.on('data', (piece) => {
  process.stderr.write(piece)
  serverSaid.push(...String(piece).split(/\r?\n/u).filter((line) => line.trim()))
  serverSaid.splice(0, Math.max(0, serverSaid.length - 12))
})
const lastWords = () => (serverSaid.length ? `; the server's last lines: ${serverSaid.join(' | ')}` : '; the server said nothing')

// Keeps the session cookie an answer brings, for what `who` asks next; most bring none.
function keepSession(who, answer) {
  const cookie = answer.headers.getSetCookie().map((one) => one.split(';')[0]).find((one) => one.startsWith('session_id='))
  if (cookie) {
    who.cookie = cookie
  }
}

// A request as a program makes it, with the session cookie in `who`.
async function ask(who, path, body) {
  const answer = await fetch(`${site}/api${path}`, { method: body ? 'POST' : 'GET', headers: { 'Content-Type': 'application/json', Cookie: who.cookie || '' }, body: body && JSON.stringify(body) })
  keepSession(who, answer)
  const data = await answer.json()
  if (!answer.ok) {
    throw new Error(`${path}: ${answer.status} ${JSON.stringify(data)}`)
  }
  return data
}

// ---- the browser, over its debugging protocol ----
const LONGEST_ANSWER = 10 * 60000 // far beyond what a busy computer needs
const LOOKED_INTO = 60000 // after so long it is written down what the page is doing: nobody can ask it once the walk has ended
const walkedPages = new Map() // by the number of its connection
const stood = []
const walkedPage = (sessionId) => walkedPages.get(sessionId) || { sessionId, name: 'the browser', where: 'on no page' }
async function lookInto(chrome, sessionId, asked) {
  const page = walkedPage(sessionId)
  const said = await whatStands(chrome, page, asked, { browser: chrome.browser })
  stood.push(said)
  console.log(`  STANDS ${said}`)
}
// Whether it is the server that is silent, when the browser is: without this nobody could tell which of the two stood still.
const serverAnswers = () =>
  fetch(site, { signal: AbortSignal.timeout(60000) }).then(
    () => 'the server does answer',
    (error) => `the server does not answer either (${error.message})`,
  )

async function openBrowser() {
  // Without its protection against floods: past 200 address changes in 10 seconds, more than a person makes and fewer than this
  // walk does, the browser drops the next ones without a word, and the walk looks at the screen it was on before.
  const opened = spawn(browser, ['--headless=new', '--remote-debugging-pipe', `--user-data-dir=${profile}`, '--no-first-run', '--no-default-browser-check', '--disable-extensions', '--disable-background-networking', '--disable-sync', '--disable-component-update', '--disable-ipc-flooding-protection', '--window-size=1400,900', 'about:blank'], { stdio: ['ignore', 'ignore', 'ignore', 'pipe', 'pipe'] })
  running.push(opened)
  const [, , , toBrowser, fromBrowser] = opened.stdio
  const { ask: say, forget, listen } = openLine(toBrowser, fromBrowser)
  const send = (method, params = {}, sessionId = undefined) => {
    const began = Date.now()
    const { number, answer } = say(method, params, sessionId)
    const looked = setTimeout(() => !sessionId || method.startsWith('Debugger.') || lookInto({ send, listen, browser: opened.pid }, sessionId, `${method} ${params.expression || ''}`).catch((error) => console.log(`  STANDS and could not be looked into: ${error.message}`)), LOOKED_INTO)
    let late
    const silence = new Promise((_done, fail) => {
      late = setTimeout(async () => {
        forget(number)
        const answers = await serverAnswers()
        fail(new Error(`the browser gave no answer to ${method} in ${LONGEST_ANSWER / 60000} minutes; ${stood.at(-1)}; ${answers}${lastWords()}`))
      }, LONGEST_ANSWER)
    })
    return Promise.race([answer, silence]).finally(() => {
      clearTimeout(looked)
      if (Date.now() - began > LOOKED_INTO) {
        console.log(`  STOOD ${walkedPage(sessionId).name}, ${walkedPage(sessionId).where}: ${method} was over after ${Math.round((Date.now() - began) / 1000)} s`)
      }
      clearTimeout(late)
    })
  }
  await send('Browser.getVersion') // it is there
  return { send, listen }
}

// Keeps the last moves of a page's address, and who made them: the router (push, replace, go) or the address itself; and
// whether it said that something was saved since the last press.
const KEEP_MOVES = `(() => {
  if (window !== top) return // a frame that lets no script run, as the website editor's, would complain of what is watched below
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

// What was sent, for a report: whoever reads it is told no password, key or code.
const withoutSecrets = (path, sent) => (/login|password|passkey|totp|key/iu.test(path) || /"(new_|old_)?(password|passwd|secret|token|code|key)"/iu.test(sent) ? `${sent.length} characters` : sent.slice(0, 1500))

// A page with cookies of its own, for one user. What goes wrong on it lands in `problems`.
async function newPage(chrome, name) {
  const { browserContextId } = await chrome.send('Target.createBrowserContext')
  const { targetId } = await chrome.send('Target.createTarget', { url: 'about:blank', browserContextId })
  const { sessionId } = await chrome.send('Target.attachToTarget', { targetId, flatten: true })
  const send = (method, params) => chrome.send(method, params, sessionId)
  let place = 'the first screen'
  const page = {
    name,
    sessionId,
    expected: () => false,
    // Where the walk is on it, said in each report; at() says it anew.
    get where() {
      return place
    },
    at(where) {
      place = where
    },
  }
  walkedPages.set(sessionId, page)
  const wrong = (text) => problems.push(`${name}, ${page.where}: ${text}`.slice(0, 2400))
  chrome.listen(({ method, params, sessionId: from }) => {
    if (from !== sessionId) {
      return
    }
    if (method === 'Page.javascriptDialogOpening') {
      // Its script stands until somebody answers, and nobody sits before this browser.
      wrong(`the browser's own window asks "${params.message}" (${params.type})`)
      send('Page.handleJavaScriptDialog', { accept: true }).catch((error) => wrong(`the browser's own window stays: ${error.message}`))
    } else if (method === 'Inspector.targetCrashed') {
      wrong('the page crashed')
    } else if (method === 'Runtime.exceptionThrown') {
      wrong(`a script stopped: ${params.exceptionDetails.exception?.description || params.exceptionDetails.text}`)
    } else if (method === 'Runtime.consoleAPICalled' && /^(error|warning|assert)$/u.test(params.type)) {
      wrong(`the console says: ${params.args.map((one) => one.value ?? one.description).join(' ')}`)
    } else if (method === 'Log.entryAdded' && params.entry.level === 'error' && params.entry.source !== 'network') {
      wrong(`the browser says: ${params.entry.text} ${params.entry.url || ''}`) // what its rules kept a page from doing; an answer is told below
    } else if (method === 'Network.responseReceived' && params.response.status >= 400 && !page.expected(params.response)) {
      const said = `${params.response.url.replace(site, '')} answered ${params.response.status}`
      const sent = chrome.send('Network.getRequestPostData', { requestId: params.requestId }, sessionId)
      sent.then(({ postData }) => wrong(`${said} to ${withoutSecrets(said, postData)}`), () => wrong(said)) // one that sent nothing
    }
  })
  await send('Runtime.enable')
  await send('Log.enable')
  await send('Network.enable')
  await send('Page.enable')
  await send('Debugger.enable') // asked for while a script runs without end it would not be heard, and without it nothing can be stopped
  await send('Page.addScriptToEvaluateOnNewDocument', { source: KEEP_MOVES })
  if (name !== 'admin') {
    // Dozens of homes drawing their moving background side by side took the whole computer: only the administrator's page moves.
    await send('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-reduced-motion', value: 'reduce' }] })
  }
  const evaluate = async (expression) => {
    const { result, exceptionDetails } = await send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true })
    if (exceptionDetails) {
      throw new Error(`${exceptionDetails.exception?.description || exceptionDetails.text} in ${expression.slice(0, 120)}`)
    }
    return result.value
  }
  // Until the screen is drawn and no answer is awaited, twice in a row: one answer can ask for the next.
  const settle = async () => {
    const still = () => evaluate(`!!document.querySelector('#app, #studio')?.children.length && !document.querySelector('.bar-progress, .st-kept.waiting') && ![...document.querySelectorAll('.empty, .st-empty')].some((one) => /^Cooking/.test(one.textContent.trim()))`)
    await until(`${page.where} to be drawn`, async () => (await still()) && (await wait(40), still()))
  }
  const count = (selector) => evaluate(`document.querySelectorAll(${valueInCode(selector)}).length`)
  const click = async (selector, at = 0) => {
    await evaluate(`window.walkedSaved = false; document.querySelectorAll(${valueInCode(selector)})[${at}].click()`)
    await settle()
  }
  // A key pressed where the cursor is, as the keyboard does it; `held`: 'Alt' or 'Shift' with it.
  const press = async (key, held = '') => {
    const code = { Backspace: 8, Enter: 13, Tab: 9, Escape: 27, ArrowLeft: 37, ArrowUp: 38, ArrowRight: 39, ArrowDown: 40 }[key]
    await evaluate('window.walkedSaved = false')
    const part = (type, more = {}) => send('Input.dispatchKeyEvent', { type, key, code: key, modifiers: { Alt: 1, Shift: 8 }[held] || 0, windowsVirtualKeyCode: code, ...more })
    await part('keyDown', key === 'Enter' ? { text: '\r' } : {})
    await part('keyUp')
    await settle()
  }
  const type = (selector, text) =>
    evaluate(`(() => { const field = document.querySelector(${valueInCode(selector)}); field.focus(); field.value = ${valueInCode(text)}; field.dispatchEvent(new Event('input', { bubbles: true })); field.dispatchEvent(new Event('change', { bubbles: true })) })()`)
  // What a screen says when something went wrong.
  const look = async (needs) => {
    visited += 1
    const said = await evaluate(`[...document.querySelectorAll('.message.error, .page > .empty .empty-title, .form-page .empty-title, .entry-problem')].map((one) => one.textContent.trim()).join(' | ')`)
    if (said) {
      wrong(`the screen says "${said}"`)
    }
    // A record without a name is called by its address, "stock.move.line,50", which tells nobody anything (2026-12-28).
    const nameless = await evaluate(`[...new Set((document.querySelector('.page')?.innerText + ' ' + document.querySelector('.dialog')?.innerText).match(/\\b[a-z]\\w*(?:[.]\\w+)+,\\d+\\b/gu) || [])].join(', ')`)
    if (nameless) {
      wrong(`a record has no name there: ${nameless}`)
    }
    // A busy computer may show "Cooking..." once more after it stood still: what does not come in half a minute is missing.
    const there = () => (needs === '.saved-tick' ? evaluate(`window.walkedSaved || !!document.querySelector('.saved-tick')`) : count(needs))
    if (needs && !(await until(needs, there, 30000).catch(() => 0))) {
      wrong(`there is no ${needs} on it; ${await evaluate(SHOWN)}`)
    }
    if (pictures) {
      const { data } = await send('Page.captureScreenshot', { format: 'png' })
      writeFileSync(join(pictures, `${String(visited).padStart(3, '0')} ${`${name} ${page.where}`.replace(/[^\w ]+/gu, '-')}.png`), Buffer.from(data, 'base64'))
    }
  }
  const go = async (hash) => {
    await evaluate(`location.hash = ${valueInCode(hash)}`)
    await wait(30)
    await settle()
  }
  const reload = async () => {
    await send('Page.reload')
    await wait(200)
    await settle()
  }
  return Object.assign(page, { send, run: evaluate, settle, count, click, press, type, look, go, reload, wrong })
}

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

// After a journey that stopped: the site loaded anew (no dialog or half-typed form is left), logged in again when the
// session went with it, at home.
async function cleanPage(page, person) {
  page.at('home again after a journey that stopped')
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

// Those a journey left on a page that is not the client's, as Studio's.
async function leftAway(people) {
  const paths = await inTurn(people, (one) => one.page.run('location.pathname').catch(() => 'nowhere'))
  return people.filter((one, at) => paths[at] !== '/')
}

// The journeys, one after the other: one that throws is a failure, and the next starts from a clean page (433). One that
// relies on what an earlier one left is not run when that one failed. What ran, failed or was never reached is counted.
const journeyCount = { planned: 0, ran: 0, failed: 0, left: [] }
const reliesOn = { seeProducts: 'seeUnits' } // the products' form shows units of measure only once seeUnits turned them on
async function runJourneys(list, given, person) {
  const failed = new Set()
  await inTurn(list, async (journey) => {
    if (failed.has(reliesOn[journey.name])) {
      journeyCount.left.push(`${journey.name} (it relies on ${reliesOn[journey.name]}, which failed)`)
      return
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
      await inTurn(new Set([person, ...(await leftAway(given.people || []))]), async (one) => {
        const shown = await one.page.run(SHOWN).catch(() => 'nothing that can be read')
        problems.push(`${one.name}, journey ${journey.name}, ${one.page.where}: it stopped: ${stopped.message}; the page: ${shown}`.slice(0, 2400))
        await one.page.look()
        await cleanPage(one.page, one)
      })
    }
  })
}

const journeysSaid = () =>
  (journeyCount.planned
    ? `journeys: ${journeyCount.ran} ran, ${journeyCount.failed} failed, ${journeyCount.planned - journeyCount.ran} never reached${journeyCount.left.length ? ` (${journeyCount.left.join('; ')})` : ''}`
    : 'journeys: the walk stopped before the first')

// Does `work(at)` for the first thing on the page that `selector` names, the second and so on, until there is none at `at`:
// they are counted anew each time, as what was pressed may show more of them, or fewer.
function eachShown(page, selector, work) {
  let at = 0
  return untilGiven(async () => {
    if (at >= (await page.count(selector))) {
      return true
    }
    await work(at)
    at += 1
    return false
  })
}

// Every way an action can be shown, and in each the buttons that change how: a calendar's scales, a chart's shapes.
const SHEET = '.sheet-table, .board, .chart-sheet, .time-sheet'
async function eachView(page) {
  const { where } = page
  const views = '.cp-right .kinds .kind'
  await eachShown(page, views, async (at) => {
    const named = await page.run(`document.querySelectorAll('${views}')[${at}].title`)
    page.at(`${where}, as ${named}`)
    await page.click(views, at)
    await page.look(SHEET)
    const inside = '.time-bar .kind.word, .chart-bar .kind'
    await eachShown(page, inside, async (one) => {
      page.at(`${where}, as ${named}, button ${one + 1}`)
      await page.click(inside, one)
      await page.look(SHEET)
    })
  })
}

// Each filter, grouping and kept search of a list on, looked at, and off again; the buttons that open a form of their own are
// walked in customFilter.
async function eachChoice(page, way) {
  await page.click('.search-toggle')
  const choice = '.sp-item:not(.sp-add)'
  await eachShown(page, choice, async (at) => {
    page.at(`${way}, choice ${at + 1} of its search`)
    await page.click(choice, at)
    const steps = '.sp-steps .sp-item' // a date opens on its months, quarters and years, or on what it is grouped by: the first stands for all
    const opens = await page.count(steps)
    if (opens) {
      await page.click(steps)
    }
    await page.look(SHEET)
    if (await page.count('.group-row')) {
      await page.click('.group-row')
      await page.look()
    }
    if (!(await page.count('.search-panel'))) {
      await page.click('.search-toggle')
    }
    if (opens && (await page.count('.facet .tag-x'))) {
      await page.click('.facet .tag-x')
    }
    if (!opens || (await page.count(steps))) {
      await page.click(choice, at)
    }
  })
  await page.click('.search-backdrop')
}

// The numbers of a form's lines that are cut off (34.75 read "34.7", 2026-12-27), and the heads the columns' button lies over.
const CUT_NUMBERS = `(() => {
  // A box for a number has its arrows beside it, which the browser leaves out of scrollWidth, but for one that is as wide as what stands in it.
  const underArrows = (one) => {
    const look = getComputedStyle(one), pen = document.createElement('canvas').getContext('2d')
    pen.font = look.font
    return one.type === 'number' && look.fieldSizing !== 'content' && pen.measureText(one.value).width + parseFloat(look.paddingLeft) + parseFloat(look.paddingRight) + 15 > one.clientWidth
  }
  const cut = [...document.querySelectorAll('.lines-frame td :is(.f-input.num, .f-read.num)')].filter((one) => one.scrollWidth > one.clientWidth + 1 || underArrows(one)).map((one) => 'the number ' + (one.value ?? one.textContent) + ' of a line is cut off: ' + one.scrollWidth + ' in ' + one.clientWidth)
  const under = [...document.querySelectorAll('.lines .columns-menu .pivot-open')].flatMap((button) => {
    const at = button.getBoundingClientRect()
    return [...button.closest('.lines').querySelectorAll('.lines-frame')].filter((frame) => frame.getBoundingClientRect().right > at.left + 1).map(() => 'the button for the columns lies over the lines')
  })
  return [...new Set([...cut, ...under])]
})()`

// The headings of a list the columns' button lies over (2026-12-30), as wide as the window is and in narrower ones. A list
// wider than the window is looked at from its end: before that its headings go by under the button, as under the window's edge.
const COVERED_HEADS = `(() => {
  const button = document.querySelector('.columns-menu:has(+ .sheet-table) .pivot-open')?.getBoundingClientRect()
  document.querySelector('.sheet-table')?.scrollTo({ left: 1e6, behavior: 'instant' })
  return [...document.querySelectorAll(button ? '.sheet-table .grid thead th' : 'none')].filter((head) => {
    const said = document.createRange()
    said.selectNodeContents(head)
    return [...said.getClientRects()].some((line) => line.width && line.right > button.left + 1 && line.left < button.right && line.bottom > button.top && line.top < button.bottom)
  }).map((head) => head.textContent.trim()).join(', ')
})()`
async function requireHeadsSeen(page) {
  await inTurn([0, 1000, 800], async (width) => {
    if (width) {
      await page.send('Emulation.setDeviceMetricsOverride', { width, height: 800, deviceScaleFactor: 1, mobile: false })
      await page.settle()
    }
    const covered = await page.run(COVERED_HEADS)
    if (covered) {
      page.wrong(`the button for the columns lies over a heading${width ? ` at ${width} wide` : ''} (${covered})`)
    }
  })
  await page.send('Emulation.clearDeviceMetricsOverride')
  await page.settle()
}

// Nothing of a form is wider than the form: it would lie over the messages beside it, as the lines of a transfer did (2026-12-25).
// Nor is one word of a line broken in two for want of room, or an empty band left above the title whose smart buttons went up.
async function requireFitting(page) {
  const wide = await page.run(`[...document.querySelectorAll('.form-body .f-form > :not(.chatter)')].filter((one) => one.scrollWidth > one.clientWidth + 1).map((one) => one.className + ': ' + one.scrollWidth + ' in ' + one.clientWidth).join(', ')`)
  if (wide) {
    page.wrong(`it is wider than its form (${wide})`)
  }
  const broken = await page.run(`[...document.querySelectorAll('.lines-frame td .f-read, .lines-frame td .f-read *')].filter((one) => one.childElementCount === 0).filter((one) => {
    const said = document.createRange()
    said.selectNodeContents(one)
    return /^\\S{2,30}$/u.test(one.textContent.trim()) && new Set([...said.getClientRects()].map((line) => Math.round(line.bottom))).size > 1
  }).map((one) => one.textContent.trim()).join(', ')`)
  if (broken) {
    page.wrong(`words of its lines are broken in two (${broken})`)
  }
  if (await page.run(`[...document.querySelectorAll('.f-sheet > .oe_button_box:empty + h1')].some((one) => getComputedStyle(one).marginTop !== '0px')`)) {
    page.wrong('an empty band stands above its title')
  }
  const cut = await page.run(CUT_NUMBERS)
  if (cut.length) {
    page.wrong(cut.join('; '))
  }
}

// The same with the window as it is and with a narrow one, where a form has the least room beside its messages.
async function insideForm(page) {
  await requireFitting(page)
  const { where } = page
  page.at(`${where}, in a narrow window`)
  await page.send('Emulation.setDeviceMetricsOverride', { width: 900, height: 800, deviceScaleFactor: 1, mobile: false })
  await page.settle()
  await page.look('.form-body')
  await requireFitting(page)
  await page.send('Emulation.clearDeviceMetricsOverride')
  await page.settle()
  page.at(where)
}

// The form that `button` of an action's list opens, with each of its tabs: a record's (`what` says which) or a new one's.
async function formBehind(page, action, what, button) {
  page.at(action.way)
  await page.go(`/a/${action.id}?v=list`)
  if (!(await page.count(button))) {
    return
  }
  page.at(`${action.way}, ${what}`)
  await page.click(button)
  if (await page.count('.row-editing')) { // a list that is typed in where it stands
    await page.look()
    await page.click('.row-acts .btn:not(.primary)')
    return
  }
  await page.look('.form-body')
  await insideForm(page)
  await eachShown(page, '.tabs .tab', async (at) => {
    page.at(`${action.way}, ${what}, tab ${at + 1}`)
    await page.click('.tabs .tab', at)
    await page.look('.tab-page')
    await insideForm(page)
  })
}

// The screens that lead to each other: an action may open Settings, and a link of Settings opens an action.
const screens = {
  // One screen an action opens, in every way it can be shown: each view, the list with its search, a record and a
  // new record with their tabs.
  async action(page, action) {
    page.at(action.way)
    await page.go(`/a/${action.id}`)
    if (await page.count('.settings-page')) {
      if (!action.fromSettings) { // a Settings link that opens Settings again is not walked twice, nor without end
        await screens.settings(page)
      }
      return
    }
    if (await page.count('.form-page')) { // what it shows is asked first, in a form
      await page.look('.form-body')
      return
    }
    await page.look(SHEET)
    await eachView(page)
    page.at(action.way)
    await page.go(`/a/${action.id}?v=list`)
    await page.look(SHEET)
    await requireHeadsSeen(page)
    if (await page.count('.search-toggle')) {
      await eachChoice(page, action.way)
    }
    await formBehind(page, action, 'a record', '.record-row')
    await formBehind(page, action, 'a new record', '.list-page .cp-left .btn.primary, .board-page .cp-left .btn.primary')
  },

  // A settings screen: each app's page of it.
  async settings(page) {
    const { where } = page
    await page.look('.setting')
    if ((await page.count('.settings-app')) === 0) {
      await screens.settingsLinks(page, where)
      return
    }
    await eachShown(page, '.settings-app', async (at) => {
      page.at(`${where}, page ${at + 1}`)
      await page.click('.settings-app', at)
      await page.look('.setting')
      await screens.settingsLinks(page, page.where)
    })
  },

  // Every link button of the Settings section on screen opens a screen: each is pressed, its screen walked as a
  // menu's is, and Settings comes back for the next.
  settingsLinks(page, where) {
    const links = '.settings-section .setting-fields > .btn.link'
    return eachShown(page, links, async (at) => {
      const before = await page.run('location.hash')
      const label = await page.run(`document.querySelectorAll(${valueInCode(links)})[${at}].textContent.replace(/^→\\s*/, '').trim()`)
      page.at(`${where}, link ${label}`)
      await page.click(links, at)
      const found = /^#\/a\/([^/?#]+)/u.exec(await page.run('location.hash'))
      if (found) {
        await screens.action(page, { id: found[1], way: page.where, fromSettings: true })
        page.at(where)
      } else {
        page.wrong(`the link "${label}" did not open an action: ${await page.run(SHOWN)}`)
      }
      await page.go(before)
      await page.look('.setting')
    })
  },
}

// The screen a menu that runs something leads to. It has no address of its own: the menu is pressed.
async function behindMenu(page, menus, action) {
  const app = menus.find((one) => actionsOf([one]).some((entry) => entry.id === action.id))
  const beside = actionsOf([app]).find((one) => one.model === 'ir.actions.act_window')
  const name = action.way.split(' / ').pop()
  page.at(action.way)
  await page.go(`/a/${beside.id}?m=${app.id}`)
  await page.look('.bar-menu')
  const before = await page.run('location.hash')
  await page.run(`[...document.querySelectorAll('.bar-menu button')].find((one) => one.textContent.trim() === ${valueInCode(name)})?.click()`)
  await page.settle()
  const after = await page.run('location.hash')
  const found = /^#\/a\/([^/?#]+)/u.exec(after)
  if (after === before || !found) {
    page.wrong(`the menu did not open a screen: ${await page.run(SHOWN)}`)
    return
  }
  await screens.action(page, { ...action, id: found[1] })
}

// Every screen a menu leads to, in every way it can be shown.
async function walkActions(page, menus) {
  // One that leads to a page of its own (Studio) is walked by the journeys.
  const actions = [...new Map(actionsOf(menus).filter((one) => one.model !== 'ir.actions.act_url').map((one) => [`${one.model} ${one.id}`, one])).values()] // two kinds of action may have one number
  const ways = actions.map((one) => one.way)
  const wanted = new Set(someActions ? chosenBy(wordsAfter('--actions'), ways) : ways)
  await inTurn(actions.filter((one) => wanted.has(one.way)), (action) => (action.model === 'ir.actions.server' ? behindMenu(page, menus, action) : screens.action(page, action)))
}

async function walk(page, menus) {
  page.at('home')
  await page.go('/')
  await page.look(menus.length ? '.home-app' : '.empty')
  // The background's panel, and each kind of background behind it; then saved as the company has it.
  await page.click('.home-edit')
  await page.look('.home-look')
  const kinds = '.home-look-kinds .chip'
  await eachShown(page, kinds, async (at) => {
    page.at(`home, background ${at + 1}`)
    await page.click(kinds, at)
    await page.look('.home-look')
  })
  // Kept as the company has it: the panel closes with no word of a problem.
  page.at('home, background as the company has it, saved')
  if ((await page.count(kinds)) === 0) {
    await page.click('.home-look-buttons .btn') // the company shows everyone the same: nothing to choose
  } else {
    await page.click(kinds, 0)
    await page.click('.home-look-buttons .btn.primary')
  }
  await until('the panel to close once saved', async () => (await page.count('.home-look')) === 0)
  await page.look(menus.length ? '.home-app' : '.empty')
  page.at('my account')
  await page.go('/account')
  await page.look()
  page.at('preferences')
  await page.go('/preferences')
  await screens.settings(page)
  await walkActions(page, menus)
}

// The administrator's first login, on the screens made for it, where they choose the password `own`. Gives their page.
async function firstLogin(chrome, own) {
  const admin = await newPage(chrome, 'admin')
  await logIn(admin, 'admin', await until('the code of the first login', () => firstLoginCode(onItsConsole)))
  admin.at('choosing the first password')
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
  return admin
}

// One user per kind: each role that is shipped alone, and one with none beyond being an employee. `boss`, whose password is
// `own`, makes them; each is logged in on a page of their own.
async function makePeople(chrome, boss, own) {
  const roles = (await ask(boss, '/models/res.groups/search', { fields: ['full_name'] })).records
  const employee = roles.find((role) => role.full_name === 'Internal User').id // a role such as Export only adds to this one
  return inTurn(roles, async (role) => {
    const login = role.full_name.toLowerCase().replace(/[^a-z]+/gu, '.')
    const first = secret()
    const chosen = secret()
    const { id } = await ask(boss, '/models/res.users/create', { values: { name: role.full_name, login, group_ids: [...new Set([employee, role.id])] } })
    await ask(boss, '/session/password/give', { id, new: first, password: own })
    const who = {}
    await ask(who, '/session/login', { login, password: first })
    await ask(who, '/session/password', { new: chosen })
    const page = await newPage(chrome, role.full_name)
    await logIn(page, login, chosen)
    return { name: role.full_name, page, who, login, chosen, id }
  })
}

const ordinaryOf = (page) => [...(/^Project . User/u.test(page.name) ? ordinaryJourneys : []), ...everybodysJourneys]

// All that the administrator, the first of `people`, does: the journeys, and every screen twice, as companies show more.
async function walkAsAdmin(chrome, people, adminJourneys) {
  const [person] = people
  const { page, who, chosen: own } = person
  const menus = await ask(who, '/menus')
  await runJourneys(adminJourneys, { page, menus, boss: who, ask, until, wait, people, newPage: (name) => newPage(chrome, name), logIn, secret, own }, person)
  const shown = await ask(who, '/menus') // with the screens of what the journeys switched on: batches of transfers
  if (!only) {
    await walk(page, shown)
    await turnOnCompanies({ page, menus: shown, boss: who, ask, until, wait })
    await walk(page, shown) // again, with all that the switches show
  } else if (someActions) {
    await walkActions(page, shown)
  }
}

// What anybody else does: the journeys of their role, and every screen they are shown.
// `admin`: whom to ask the server as for what they may not know.
async function walkAsOrdinary(person, admin) {
  const { page, who } = person
  const menus = await ask(who, '/menus')
  await page.reload() // what was switched on since they logged in
  await runJourneys(ordinaryOf(page), { page, menus, boss: who, admin, ask, until, wait }, person)
  await walk(page, menus)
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

  const own = secret()
  const admin = await firstLogin(chrome, own)
  const boss = {}
  await ask(boss, '/session/login', { login: 'admin', password: own })
  const people = [{ name: 'admin', page: admin, who: boss, login: 'admin', chosen: own }, ...(await makePeople(chrome, boss, own))]
  const names = journeys.map((one) => one.name)
  const wanted = new Set(only ? chosenBy(wordsAfter('--only'), names) : names)
  const adminJourneys = journeys.filter((one) => wanted.has(one.name))
  const others = only ? [] : people.slice(1)
  journeyCount.planned = adminJourneys.length + (only ? 0 : others.reduce((sum, one) => sum + ordinaryOf(one.page).length, 0) + 1) // and the login journey
  await walkAsAdmin(chrome, people, adminJourneys)
  await inTurn(others, (person) => walkAsOrdinary(person, boss))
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
  // Windows takes a killed browser down in its own time (22 s were measured with one page that stood still, two minutes on a full
  // computer): neither its connection nor its end is waited for.
  running.reverse().forEach((child) => {
    child.kill()
    child.stdio.forEach((pipe) => pipe?.destroy())
    child.unref()
  })
  await wait(500)
  const cleaned = spawnSync(program('strata_tests'), ['--clean', run], { cwd: built, encoding: 'utf8', env: withPostgresOnPath() })
  if (cleaned.status !== 0) {
    problems.push(`what the walk made stays in the database (--clean ended with ${cleaned.status}): ${`${cleaned.stdout}${cleaned.stderr}`.trim().split(/\r?\n/u).join(' | ')}`)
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
process.exitCode = problems.length || failure ? 1 : 0
