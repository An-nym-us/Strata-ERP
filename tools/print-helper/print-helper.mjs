// Prints the documents sent to a Strata print station through the operating system, without a browser left open.
// All settings come from environment variables; see README.md beside this file.
import { execFile } from 'node:child_process'
import { randomUUID } from 'node:crypto'
import { statSync } from 'node:fs'
import { mkdtemp, rm, unlink, writeFile } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { isAbsolute, join } from 'node:path'
import { setTimeout as wait } from 'node:timers/promises'

const mostDownloadBytes = 50 * 1024 * 1024
const pdfSignature = Buffer.from('%PDF-')
const twoFactorMessage = 'The printing account must be one without two-factor sign-in.'

// The account needs a code after its password; this program never asks for one, so the run must end.
class TwoFactorSignInError extends Error {}

// The server did not do what it was asked. `isFinal`: it heard the call and will answer the same however often it is asked,
// which is not so when it failed, was busy or in a clash, or wants the account logged in again or its password changed first.
class RefusedError extends Error {
  constructor(status, description, code = '') {
    super(`The server answered HTTP ${status} ${description}.`)
    this.isFinal = status >= 400 && status < 500 && ![401, 408, 409, 429].includes(status) && code !== 'password_change_required'
  }
}

// The server permanently refused the account's login; retrying every three seconds would only repeat the refusal.
class LoginRefusedError extends Error {}

// Sends a request with the session cookie. A 401 logs in again and sends the same request once more.
async function fetchWithSession(helper, path, options = {}) {
  let answer
  for (let attempt = 0; attempt < 2; attempt += 1) {
    answer = await fetch(`${helper.server}${path}`, {
      ...options,
      headers: { ...(options.headers || {}), Cookie: helper.cookie },
      redirect: 'error',
      signal: helper.shutdown.signal,
    })
    if (answer.status !== 401 || attempt === 1) {
      return answer
    }
    await cancelBody(answer)
    helper.cookie = ''
    await logIn(helper)
  }
  return answer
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
    throw new Error(`The server sent an invalid JSON answer for ${path}.`)
  }
}

// Releases an answer whose bytes are not wanted, without letting a cancellation failure hide the real error.
async function cancelBody(answer) {
  if (answer.body) {
    await answer.body.cancel().catch(() => {})
  }
}

// Logs in with the configured account and keeps only its session cookie. A second sign-in step stops the run.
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
    throw new Error(`Could not reach the server to log in: ${describeError(error)}`)
  }
  if (!answer.ok) {
    const code = await refusalCodeFrom(answer)
    if (answer.status === 401 && code === 'code_required') {
      throw new TwoFactorSignInError(twoFactorMessage)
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
  helper.cookie = cookie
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

// Refuses a non-successful answer. A two-factor setup gate stops the run; other refusals become a status-only error.
async function throwForRefusal(answer, description) {
  const status = answer.status
  if (status === 403) {
    const code = await refusalCodeFrom(answer)
    if (code === 'two_factor_required') {
      throw new TwoFactorSignInError(twoFactorMessage)
    }
    throw new RefusedError(status, description, code)
  }
  await cancelBody(answer)
  throw new RefusedError(status, description)
}

// Keeps only the session cookie, never the remembered-device cookie. Strata prefixes the same cookie with __Secure-
// when it answers over HTTPS.
function sessionCookieFrom(answer) {
  for (const header of answer.headers.getSetCookie()) {
    const pair = header.split(';', 1)[0].trim()
    const equal = pair.indexOf('=')
    const name = equal < 0 ? '' : pair.slice(0, equal)
    if ((name === 'session_id' || name === '__Secure-session_id') && equal < pair.length - 1) {
      return pair
    }
  }
  return ''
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

// Errors that cannot be cured by trying again on the next round of the loop.
function isPermanentSignInError(error) {
  return error instanceof TwoFactorSignInError || error instanceof LoginRefusedError
}

// A bounded, single-line description of an error; stack traces and response bodies never reach the log.
function describeError(error) {
  const message = error instanceof Error ? error.message : String(error)
  const cause = error instanceof Error ? error.cause : null
  const code = cause && typeof cause === 'object' && 'code' in cause ? String(cause.code) : ''
  const line = `${message || 'Unknown error'}${code ? ` (${code})` : ''}`
    .replace(/[\u0000-\u001f\u007f-\u009f]+/g, ' ')
    .replace(/\s+/g, ' ')
    .trim()
  return line.length > 400 ? `${line.slice(0, 397)}...` : line
}

// Finds the logged-in user's id, which the printer search uses as station_user_id.
async function loadUserId(helper) {
  const account = await requestJson(helper, '/session')
  if (account?.must_set_up_two_factor === true) {
    throw new TwoFactorSignInError(twoFactorMessage)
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
    helper.printerIds = await findPrinterIds(helper)
    if (!helper.printerIds.length && !helper.saidNoPrinter) {
      console.error('No printer names this printing account as its machine any more. It is looked for again.')
    }
    helper.saidNoPrinter = !helper.printerIds.length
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
      helper.printerIds = []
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
async function endJob(helper, jobId, printed) {
  for (;;) {
    const isLast = helper.stopping
    try {
      const asking = isLast ? { ...helper, shutdown: { signal: AbortSignal.timeout(helper.lastWordWithin) } } : helper
      return await tellOfJob(asking, jobId, 'end_claim', printed)
    } catch (error) {
      if (!printed || isLast || error.isFinal || isPermanentSignInError(error)) {
        throw error
      }
      if (!helper.stopping) {
        console.error(`Job ${jobId} was printed but the server could not be told: ${describeError(error)}. It is told again.`)
        await wait(helper.askEvery, undefined, { signal: helper.shutdown.signal }).catch(() => {}) // cut short when it is stopped
      }
    }
  }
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
  const reader = answer.body?.getReader()
  if (!reader) {
    return { skipped: 'the document is empty' }
  }
  const chunks = []
  let total = 0
  for (;;) {
    const { done, value } = await reader.read()
    if (done) {
      break
    }
    total += value.byteLength
    if (total > mostDownloadBytes) {
      await reader.cancel().catch(() => {})
      return { skipped: 'the document is larger than 50 MB' }
    }
    chunks.push(Buffer.from(value.buffer, value.byteOffset, value.byteLength))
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

// The print program gets the system's ordinary environment, but not the Strata printing password it never needs.
function printEnvironment() {
  const environment = {}
  for (const [name, value] of Object.entries(process.env)) {
    if (name.toUpperCase() !== 'STRATA_PRINT_PASSWORD') {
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
    await printPdfFile(helper, filePath)
    return true
  } catch (error) {
    if (isPermanentSignInError(error)) {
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

// Prints one job after the other until none waits, checking for Ctrl+C between them. One that did not print waits a minute
// on the server, so that those after it have their turn; one of a stopped run is free again when its two minutes are over.
async function printWaitingJobs(helper) {
  while (!helper.stopping) {
    const jobId = await claimNextJob(helper)
    if (jobId === null) {
      return
    }
    const printed = await printOneJob(helper, jobId)
    if (helper.stopping && !printed) {
      return
    }
    try {
      await endJob(helper, jobId, printed)
    } catch (error) {
      if (printed) {
        console.error(`Job ${jobId} was printed but the server was not told so: ${describeError(error).replace(/\.$/, '')}. It may print again.`)
      }
      if (isPermanentSignInError(error)) {
        throw error // the account has another password, was archived or needs a code: the run ends
      }
      continue
    }
    if (printed) {
      console.log(`Printed job ${jobId}.`)
    }
  }
}

// Performs startup once, then asks every three seconds until Ctrl+C or a permanent refusal. Temporary server or
// network failures are reported in one line and tried again on the next round.
export async function runHelper(helper) {
  try {
    await logIn(helper)
    helper.userId = await loadUserId(helper)
    helper.printerIds = await findPrinterIds(helper)
    if (helper.printerIds.length === 0) {
      console.error('No printer names this printing account as its machine; configure one in Settings, Printers.')
      return 1
    }
  } catch (error) {
    if (helper.stopping) {
      return 0
    }
    if (isPermanentSignInError(error)) {
      console.error(error.message)
      return 1
    }
    console.error(`Print helper could not start: ${describeError(error)}`)
    return 1
  }
  const count = helper.printerIds.length
  console.log(`Print helper watching ${count} printer${count === 1 ? '' : 's'}. Press Ctrl+C to stop.`)
  while (!helper.stopping) {
    try {
      await printWaitingJobs(helper)
    } catch (error) {
      if (helper.stopping) {
        break
      }
      if (isPermanentSignInError(error)) {
        console.error(error.message)
        return 1
      }
      console.error(`Could not check for printing jobs: ${describeError(error)}`)
    }
    if (helper.stopping) {
      break
    }
    try {
      await wait(helper.askEvery, undefined, { signal: helper.shutdown.signal })
    } catch (error) {
      if (!helper.stopping) {
        console.error(`Print helper stopped: ${describeError(error)}`)
        return 1
      }
    }
  }
  return 0
}

// Validates settings, creates the run's temporary folder, runs the helper and removes that folder on every exit.
async function main() {
  let helper = null
  let exitCode = 0
  try {
    const configuration = configurationFromEnvironment(process.env)
    helper = makeHelper(configuration)
    stopOnSignal(helper)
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
