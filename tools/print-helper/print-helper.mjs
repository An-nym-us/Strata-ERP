// Prints the documents sent to a Strata print station through the operating system, without a browser left open.
// All settings come from environment variables; see README.md beside this file.
import { execFile } from 'node:child_process'
import { randomUUID } from 'node:crypto'
import { statSync } from 'node:fs'
import { mkdtemp, rm, unlink, writeFile } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { isAbsolute, join } from 'node:path'
import { setTimeout as wait } from 'node:timers/promises'
import { promisify } from 'node:util'

import { untilGiven } from '../../client/src/shared/in-turn.js'

const mostDownloadBytes = 50 * 1024 * 1024
const pdfSignature = Buffer.from('%PDF-')
const twoFactorMessage = 'The printing account must be one without two-factor sign-in.'

// The server did not do what it was asked. `isFinal`: it heard the call and will answer the same however often it is asked,
// which is not so when it failed, was busy or in a clash, or wants the account logged in again or its password changed first.
function refusal(status, description, code = '') {
  const isFinal = status >= 400 && status < 500 && ![401, 408, 409, 429].includes(status) && code !== 'password_change_required'
  return Object.assign(new Error(`The server answered HTTP ${status} ${description}.`), { isFinal })
}

// The account cannot log in: the server refused it for good, or wants a code after its password, which this program never asks
// for. Trying again every three seconds would only repeat the refusal, so the run must end.
class LoginRefusedError extends Error {}

// A bounded, single-line description of an error; stack traces and response bodies never reach the log.
function describeError(error) {
  const message = error instanceof Error ? error.message : String(error)
  const cause = error instanceof Error ? error.cause : null
  const code = cause && typeof cause === 'object' && 'code' in cause ? String(cause.code) : ''
  const line = `${message || 'Unknown error'}${code ? ` (${code})` : ''}`
    .replace(/\p{Cc}+/gu, ' ')
    .replace(/\s+/gu, ' ')
    .trim()
  return line.length > 400 ? `${line.slice(0, 397)}...` : line
}

// Releases an answer whose bytes are not wanted, without letting a cancellation failure hide the real error.
async function cancelBody(answer) {
  if (answer.body) {
    await answer.body.cancel().catch(() => {})
  }
}

// Returns the error code of a non-successful answer, or nothing when it has no JSON error code. Its words are never
// logged; the answer body is consumed here.
async function refusalCodeFrom(answer) {
  try {
    const data = await answer.json()
    return typeof data?.error?.code === 'string' ? data.error.code : ''
  } catch {
    return ''
  }
}

// Keeps only the session cookie, never the remembered-device cookie. Strata prefixes the same cookie with __Host-
// when it answers over HTTPS (__Secure- before version 1.6).
function sessionCookieFrom(answer) {
  for (const header of answer.headers.getSetCookie()) {
    const pair = header.split(';', 1)[0].trim()
    const equal = pair.indexOf('=')
    const name = equal < 0 ? '' : pair.slice(0, equal)
    if (['session_id', '__Host-session_id', '__Secure-session_id'].includes(name) && equal < pair.length - 1) {
      return pair
    }
  }
  return ''
}

// Logs in with the configured account and gives its session cookie, the only one that is kept. A second sign-in step stops the run.
async function logIn(helper) {
  let answer
  try {
    answer = await fetch(`${helper.server}/api/session/login`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ login: helper.login, password: helper.password }),
      redirect: 'error',
      signal: helper.shutdown.signal,
    })
  } catch (error) {
    throw new Error(`Could not reach the server to log in: ${describeError(error)}`, { cause: error })
  }
  if (!answer.ok) {
    const code = await refusalCodeFrom(answer)
    if (answer.status === 401 && code === 'code_required') {
      throw new LoginRefusedError(twoFactorMessage)
    }
    if (answer.status === 401) {
      throw new LoginRefusedError('The server refused the login. Check STRATA_PRINT_LOGIN and STRATA_PRINT_PASSWORD.')
    }
    if (answer.status === 403) {
      throw new LoginRefusedError('The server refused the printing account its login (HTTP 403).')
    }
    throw new Error(`The server answered HTTP ${answer.status} to the login.`)
  }
  const cookie = sessionCookieFrom(answer)
  await cancelBody(answer)
  if (!cookie) {
    throw new Error('The server did not return a session cookie for the printing account.')
  }
  return cookie
}

// Refuses a non-successful answer. A two-factor setup gate stops the run; other refusals become a status-only error.
async function throwForRefusal(answer, description) {
  const {status} = answer
  if (status === 403) {
    const code = await refusalCodeFrom(answer)
    if (code === 'two_factor_required') {
      throw new LoginRefusedError(twoFactorMessage)
    }
    throw refusal(status, description, code)
  }
  await cancelBody(answer)
  throw refusal(status, description)
}

// Takes in what the server said of this run: its session cookie, its user or its printers.
const takeIn = (helper, known) => Object.assign(helper, known)

// Logs in again when the session `refused` has ended: once, however many requests were refused with it. A request whose
// refusal comes after another has logged in goes on with the new session, and does not take it from the others.
function renewSession(helper, refused) {
  if (helper.cookie !== refused) {
    return Promise.resolve()
  }
  helper.loggingIn ??= logIn(helper)
    .then((cookie) => takeIn(helper, { cookie }))
    .finally(() => takeIn(helper, { loggingIn: null }))
  return helper.loggingIn
}

// Sends a request with the session cookie. A 401 logs in again and sends the same request once more.
async function fetchWithSession(helper, path, options = {}) {
  const send = (cookie) =>
    fetch(`${helper.server}${path}`, {
      ...options,
      headers: { ...(options.headers || {}), Cookie: cookie },
      redirect: 'error',
      signal: helper.shutdown.signal,
    })
  const { cookie } = helper
  const answer = await send(cookie)
  if (answer.status !== 401) {
    return answer
  }
  await cancelBody(answer)
  await renewSession(helper, cookie)
  return send(helper.cookie)
}

// Sends JSON (POST when a body is given, GET otherwise) and returns the parsed answer. Refusals are reported by
// status only, so a server's words are never repeated into the log.
async function requestJson(helper, path, body) {
  const hasBody = body !== undefined
  const answer = await fetchWithSession(helper, `/api${path}`, {
    method: hasBody ? 'POST' : 'GET',
    headers: hasBody ? { 'Content-Type': 'application/json' } : {},
    body: hasBody ? JSON.stringify(body) : undefined,
  })
  if (!answer.ok) {
    await throwForRefusal(answer, `for ${path}`)
  }
  try {
    return await answer.json()
  } catch (error) {
    if (helper.stopping) {
      throw error
    }
    throw new Error(`The server sent an invalid JSON answer for ${path}.`, { cause: error })
  }
}

// Returns an origin with no credentials, path, query or fragment; plain HTTP is accepted only for the local machine.
function serverAddressFrom(said) {
  if (!said) {
    throw new Error('STRATA_SERVER is not set.')
  }
  let address
  try {
    address = new URL(said)
  } catch {
    throw new Error('STRATA_SERVER is not a valid address.')
  }
  const local = address.hostname === 'localhost' || address.hostname === '127.0.0.1' || address.hostname === '[::1]'
  if (address.protocol !== 'https:' && !(address.protocol === 'http:' && local)) {
    throw new Error('STRATA_SERVER must use https://; plain http:// is allowed only for localhost, 127.0.0.1, or [::1].')
  }
  if (address.username || address.password) {
    throw new Error('STRATA_SERVER must not contain a user name or password.')
  }
  if (address.pathname !== '/' || address.search || address.hash) {
    throw new Error('STRATA_SERVER must be only an address, with no path, query, or fragment.')
  }
  return address.origin
}

// Reads the Windows print program from SUMATRA_PDF and requires the full path of an existing file.
function sumatraPathFromEnvironment(environment) {
  const executable = environment.SUMATRA_PDF
  if (!executable) {
    throw new Error('SUMATRA_PDF must be set to the full path of SumatraPDF.exe to print on Windows.')
  }
  if (!isAbsolute(executable)) {
    throw new Error('SUMATRA_PDF must be the full path of SumatraPDF.exe.')
  }
  let isFile = false
  try {
    isFile = statSync(executable).isFile()
  } catch {
    // The clear message below covers a missing path as well as a path that cannot be read.
  }
  if (!isFile) {
    throw new Error('SUMATRA_PDF does not name an existing SumatraPDF.exe file.')
  }
  return executable
}

// Chooses the direct print command for this operating system. The only arguments before the file are fixed flags
// and, on Linux, the optional printer name; no shell parses any of them.
function printProgramFromEnvironment(environment) {
  if (process.platform === 'win32') {
    const executable = sumatraPathFromEnvironment(environment)
    return { executable, argumentsBeforeFile: ['-print-to-default', '-silent'] }
  }
  if (process.platform === 'linux') {
    const printer = environment.PRINTER_NAME
    return { executable: 'lp', argumentsBeforeFile: printer ? ['-d', printer] : [] }
  }
  throw new Error('This print helper runs only on Windows and Linux.')
}

// Reads and checks all five settings from the environment. An absent or empty login or password is refused before
// any request is sent.
function configurationFromEnvironment(environment) {
  const server = serverAddressFrom(environment.STRATA_SERVER)
  const login = environment.STRATA_PRINT_LOGIN
  const password = environment.STRATA_PRINT_PASSWORD
  if (!login || !password) {
    throw new Error('STRATA_PRINT_LOGIN and STRATA_PRINT_PASSWORD must both be set.')
  }
  return { server, login, password, printProgram: printProgramFromEnvironment(environment) }
}

// Creates the state kept for this run.
export function makeHelper(configuration) {
  return {
    askEvery: 3000, // how long it waits before it asks again, in milliseconds
    renewEvery: 30000, // the server keeps a job for this run for two minutes; while one is printing it is asked for again this often
    lastWordWithin: 5000, // how long after Ctrl+C the server may take to hear that the last job was printed
    ...configuration,
    station: randomUUID(), // what the server knows this run by, as several may use one account
    temporaryFolder: '',
    cookie: '',
    loggingIn: null, // the login under way, which every request refused meanwhile waits for
    userId: 0,
    printerIds: [], // none: they are read again before the next job is asked for
    saidNoPrinter: false,
    stopping: false,
    shutdown: new AbortController(),
  }
}

// Stops new work and aborts current requests and printing.
export function stopHelper(helper) {
  helper.stopping = true
  helper.shutdown.abort()
}

// The first Ctrl+C or SIGTERM stops the run; cleanup still runs before exit.
function stopOnSignal(helper) {
  const stop = () => stopHelper(helper)
  process.once('SIGINT', stop)
  process.once('SIGTERM', stop)
}

// A positive integer id is the only part of server data allowed in a URL path or a file name.
function isPositiveId(value) {
  return Number.isSafeInteger(value) && value > 0
}

// Finds the logged-in user's id, which the printer search uses as station_user_id.
async function loadUserId(helper) {
  const account = await requestJson(helper, '/session')
  if (account?.must_set_up_two_factor === true) {
    throw new LoginRefusedError(twoFactorMessage)
  }
  if (!isPositiveId(account?.uid)) {
    throw new Error('The server did not say which user is logged in.')
  }
  return account.uid
}

// Finds this account's printers. They are read when the helper starts and again when the server refuses them (claimNextJob);
// printers added in between are picked up only by restarting the helper.
async function findPrinterIds(helper) {
  const answer = await requestJson(helper, '/models/ir.printer/search', {
    domain: [['station_user_id', '=', helper.userId]],
    fields: ['name'],
  })
  if (!Array.isArray(answer?.records)) {
    throw new Error('The server sent an invalid printer list.')
  }
  const printerIds = answer.records.map((record) => record?.id)
  if (!printerIds.every(isPositiveId)) {
    throw new Error('The server sent a printer without a valid id.')
  }
  return printerIds
}

// Whether there are printers to ask for, which are read again when none are known. That there are none is said once.
async function hasPrinters(helper) {
  if (!helper.printerIds.length) {
    const printerIds = await findPrinterIds(helper)
    if (!printerIds.length && !helper.saidNoPrinter) {
      console.error('No printer names this printing account as its machine any more. It is looked for again.')
    }
    takeIn(helper, { printerIds, saidNoPrinter: !printerIds.length })
  }
  return helper.printerIds.length > 0
}

// Takes the oldest job no other station has, for this run alone: its id, or null when none waits. The server refuses the call
// for all the printers when one of them was deleted or given to another account or company: which there are is read again then,
// so that the others go on printing.
async function claimNextJob(helper) {
  if (!(await hasPrinters(helper))) {
    return null
  }
  let answer
  try {
    answer = await requestJson(helper, '/models/ir.printer/call/claim_job', { ids: helper.printerIds, args: [helper.station] })
  } catch (error) {
    if (error.isFinal) {
      takeIn(helper, { printerIds: [] })
    }
    throw error
  }
  if (!Array.isArray(answer?.result) || !answer.result.every(isPositiveId)) {
    throw new Error('The server sent an invalid waiting job.')
  }
  return answer.result[0] ?? null
}

// Tells the server of a job this run has: that it goes on having it (renew_claim), or whether it was printed (end_claim).
function tellOfJob(helper, jobId, method, ...rest) {
  return requestJson(helper, `/models/ir.printer.job/call/${method}`, { ids: [jobId], args: [helper.station, ...rest] })
}

// Tells the server what came of a job. That it was printed is said until the server has heard it, as it would be printed again
// otherwise; a refusal ends it too: another station has the job by now, or it is gone, as an earlier call was heard and only
// its answer lost. One that did not print is free again by itself when its two minutes are over. A run that was stopped, which
// cut off what it was asking, says it once more in a few seconds of its own.
function endJob(helper, jobId, printed) {
  return untilGiven(async () => {
    const isLast = helper.stopping
    try {
      // Of its own is also the login it may need: one that was under way was cut off with the rest.
      const asking = isLast ? { ...helper, loggingIn: null, shutdown: { signal: AbortSignal.timeout(helper.lastWordWithin) } } : helper
      await tellOfJob(asking, jobId, 'end_claim', printed)
      return true
    } catch (error) {
      if (!printed || isLast || error.isFinal || error instanceof LoginRefusedError) {
        throw error
      }
      if (!helper.stopping) {
        console.error(`Job ${jobId} was printed but the server could not be told: ${describeError(error)}. It is told again.`)
        await wait(helper.askEvery, undefined, { signal: helper.shutdown.signal }).catch(() => {}) // cut short when it is stopped
      }
      return false
    }
  })
}

// The id of a job's document, or null when it has none.
async function documentOf(helper, jobId) {
  const answer = await requestJson(helper, '/models/ir.printer.job/read', { ids: [jobId], fields: ['document_id'] })
  const documentId = answer?.records?.[0]?.document_id?.id
  return isPositiveId(documentId) ? documentId : null
}

// Reads a download up to the size limit and accepts only bytes that begin with the PDF signature. Reading stops and
// the stream is cancelled as soon as the limit would be crossed.
async function readPdfDownload(answer) {
  if (!answer.body) {
    return { skipped: 'the document is empty' }
  }
  const chunks = []
  let total = 0
  for await (const piece of answer.body) { // leaving the loop cancels the stream
    total += piece.byteLength
    if (total > mostDownloadBytes) {
      return { skipped: 'the document is larger than 50 MB' }
    }
    chunks.push(piece)
  }
  const bytes = Buffer.concat(chunks, total)
  if (bytes.length < pdfSignature.length || !bytes.subarray(0, pdfSignature.length).equals(pdfSignature)) {
    return { skipped: 'the document is not a PDF' }
  }
  return { bytes }
}

// Downloads one job's document with the session cookie, refusing by declared size before reading when possible.
async function downloadDocument(helper, documentId) {
  const answer = await fetchWithSession(helper, `/api/files/${documentId}/content`, { method: 'GET' })
  if (!answer.ok) {
    await throwForRefusal(answer, 'for the document')
  }
  const declared = answer.headers.get('content-length')
  if (declared !== null && Number(declared) > mostDownloadBytes) {
    await cancelBody(answer)
    return { skipped: 'the document is larger than 50 MB' }
  }
  return readPdfDownload(answer)
}

// Whether this program runs with every right there is on its machine: as root, or on Windows as the system or an administrator
// whose rights were given out in full. What the server sends is read by the print program with the same rights.
export async function hasEveryRight({ platform = process.platform, uid = process.getuid?.(), run = promisify(execFile) } = {}) {
  if (platform !== 'win32') {
    return uid === 0
  }
  try {
    const { stdout } = await run(join(process.env.SystemRoot || 'C:\\Windows', 'System32', 'whoami.exe'), ['/groups', '/fo', 'csv', '/nh'], { windowsHide: true })
    return /"S-1-16-(12288|16384)"/u.test(stdout) // the numbers of these two levels, the same in every language
  } catch {
    return false // not known: nothing is said
  }
}

// The print program gets the system's ordinary environment, but none of Strata's settings, the password among them.
function printEnvironment() {
  const environment = {}
  for (const [name, value] of Object.entries(process.env)) {
    if (!name.toUpperCase().startsWith('STRATA_')) {
      environment[name] = value
    }
  }
  return environment
}

// Runs the chosen program directly, with the downloaded file as its last argument and never through a shell.
function printPdfFile(helper, filePath) {
  return new Promise((resolve, reject) => {
    execFile(
      helper.printProgram.executable,
      [...helper.printProgram.argumentsBeforeFile, filePath],
      { shell: false, signal: helper.shutdown.signal, windowsHide: true, env: printEnvironment() },
      (error) => {
        if (error) {
          reject(error)
        } else {
          resolve()
        }
      },
    )
  })
}

// Removes one job's temporary file; a missing file is already clean, and any other failure is only reported.
async function deleteTemporaryFile(filePath) {
  try {
    await unlink(filePath)
  } catch (error) {
    if (error?.code !== 'ENOENT') {
      console.error(`Could not delete a temporary PDF: ${describeError(error)}.`)
    }
  }
}

// Downloads, verifies and prints one job: true only when the print program ended with exit code 0. The job is asked for again
// just before it is printed and while it is, so that no other station prints it too; the file is deleted on every path.
async function printOneJob(helper, jobId) {
  const filePath = join(helper.temporaryFolder, `job-${jobId}.pdf`)
  let renewing
  try {
    const documentId = await documentOf(helper, jobId)
    const download = documentId ? await downloadDocument(helper, documentId) : { skipped: 'it has no document' }
    if (download.skipped) {
      console.error(`Skipped job ${jobId}: ${download.skipped}; it is tried again later.`)
      return false
    }
    await writeFile(filePath, download.bytes, { mode: 0o600 })
    await tellOfJob(helper, jobId, 'renew_claim')
    renewing = setInterval(() => tellOfJob(helper, jobId, 'renew_claim').catch(() => {}), helper.renewEvery)
    // review: only the size and first letters of the document were looked at: what else keeps a bad one from the print program here
    await printPdfFile(helper, filePath)
    return true
  } catch (error) {
    if (error instanceof LoginRefusedError) {
      throw error
    }
    if (!helper.stopping) {
      console.error(`Could not print job ${jobId}: ${describeError(error)}. It is tried again later.`)
    }
    return false
  } finally {
    clearInterval(renewing)
    await deleteTemporaryFile(filePath)
  }
}

// Prints the job that has waited longest, and says whether that was all: none waits, or the run was stopped. One that did not
// print waits a minute on the server, so that those after it have their turn; one of a stopped run is free again when its two
// minutes are over.
async function printNextJob(helper) {
  if (helper.stopping) {
    return true
  }
  const jobId = await claimNextJob(helper)
  if (jobId === null) {
    return true
  }
  const printed = await printOneJob(helper, jobId)
  if (helper.stopping && !printed) {
    return true
  }
  try {
    await endJob(helper, jobId, printed)
    if (printed) {
      console.log(`Printed job ${jobId}.`)
    }
  } catch (error) {
    if (printed) {
      console.error(`Job ${jobId} was printed but the server was not told so: ${describeError(error).replace(/\.$/u, '')}. It may print again.`)
    }
    if (error instanceof LoginRefusedError) {
      throw error // the account has another password, was archived or needs a code: the run ends
    }
  }
  return false
}

// Logs in and finds the account's printers. Gives nothing when the run can begin, else { exitCode }, with the reason said.
async function startUp(helper) {
  try {
    takeIn(helper, { cookie: await logIn(helper) })
    takeIn(helper, { userId: await loadUserId(helper) })
    takeIn(helper, { printerIds: await findPrinterIds(helper) })
  } catch (error) {
    if (helper.stopping) {
      return { exitCode: 0 }
    }
    console.error(error instanceof LoginRefusedError ? error.message : `Print helper could not start: ${describeError(error)}`)
    return { exitCode: 1 }
  }
  const count = helper.printerIds.length
  if (count === 0) {
    console.error('No printer names this printing account as its machine; configure one in Settings, Printers.')
    return { exitCode: 1 }
  }
  console.log(`Print helper watching ${count} printer${count === 1 ? '' : 's'}. Press Ctrl+C to stop.`)
  return null
}

// Prints what waits, one job after the other, then waits until it is time to ask again. Gives { exitCode } when the run is over.
async function doRound(helper) {
  try {
    await untilGiven(() => printNextJob(helper))
  } catch (error) {
    if (!helper.stopping && error instanceof LoginRefusedError) {
      console.error(error.message)
      return { exitCode: 1 }
    }
    if (!helper.stopping) {
      console.error(`Could not check for printing jobs: ${describeError(error)}`)
    }
  }
  if (!helper.stopping) {
    await wait(helper.askEvery, undefined, { signal: helper.shutdown.signal }).catch(() => {}) // cut short when it is stopped
  }
  return helper.stopping ? { exitCode: 0 } : null
}

// Performs startup once, then asks every three seconds until Ctrl+C or a permanent refusal. Temporary server or
// network failures are reported in one line and tried again on the next round.
export async function runHelper(helper) {
  const { exitCode } = (await startUp(helper)) || (await untilGiven(() => doRound(helper)))
  return exitCode
}

// Validates settings, creates the run's temporary folder, runs the helper and removes that folder on every exit.
async function main() {
  let helper = null
  let exitCode = 0
  try {
    const configuration = configurationFromEnvironment(process.env)
    helper = makeHelper(configuration)
    stopOnSignal(helper)
    if (await hasEveryRight()) {
      console.error('Warning: this runs with every right on this machine, and so does the program that prints what the server sends. Give it an account of its own (README.md, "An account of its own").')
    }
    if (!helper.stopping) {
      helper.temporaryFolder = await mkdtemp(join(tmpdir(), 'strata-print-'))
      if (!helper.stopping) {
        exitCode = await runHelper(helper)
      }
    }
  } catch (error) {
    if (!helper?.stopping) {
      console.error(`Print helper stopped: ${describeError(error)}`)
      exitCode = 1
    }
  } finally {
    if (helper?.temporaryFolder) {
      try {
        await rm(helper.temporaryFolder, { recursive: true, force: true, maxRetries: 3, retryDelay: 100 })
      } catch (error) {
        console.error(`Could not remove the temporary folder: ${describeError(error)}`)
        exitCode = 1
      }
    }
  }
  return exitCode
}

if (import.meta.main) {
  process.exitCode = await main() // not when a test loads it
}
