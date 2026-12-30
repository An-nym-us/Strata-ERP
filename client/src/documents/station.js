// The work of the Print Station apart from its page (PrintStation.vue): taking the next document for this station alone,
// printing it in the browser, and telling the server how that went.
import { api, session } from '../server/api.js'
import { addressOf } from '../files/files.js'
import { untilGiven } from '../shared/in-turn.js'
import { t } from '../shared/texts.js'

// How long a browser is given to show a PDF, so that one it cannot show never holds up the next.
const longestShowing = 15000
// How long the browser's print window may stay open, and how long is waited for it to open at all. Both are shorter than the
// two minutes the server keeps the document for this station.
const longestPrinting = 60000
const longestOpening = 3000
// How long is waited before the server is told once more that a document was printed.
const tellAgainAfter = 3000

// What one opened page calls itself towards the server: two pages of one account are two stations, and so is a page that was
// loaded again. (crypto.randomUUID is not there on a page that came over plain http.)
export const newStationName = () => [...crypto.getRandomValues(new Uint32Array(4))].map((part) => part.toString(36)).join('-')

// Prints a PDF in a frame of its own; true once the browser has taken it, false when it refused (a browser that keeps a PDF
// frame from the page) or showed none. Once print() was called the answer is never false: said wrongly, the document would be
// printed over and over. A browser prints one document of a page at a time and drops a second one, so the end is waited for:
// "afterprint" where the browser says it. Chrome 159 does not of a PDF frame (tried with its print window): there the page
// loses the focus while the print window is open, for a moment only with --kiosk-printing, and gets it back at the end. A page
// that is not in front has no focus to lose, and goes on after three seconds.
// Note: that --kiosk-printing moves the focus as the print window does was not tried, as it needs a printer
export function printPdf(bytes) {
  return new Promise((done) => {
    const frame = document.createElement('iframe')
    const address = URL.createObjectURL(new Blob([bytes], { type: 'application/pdf' }))
    let timer = 0
    const heard = new AbortController() // what is listened to, until it is over
    const finish = (printed) => {
      clearTimeout(timer)
      heard.abort()
      frame.remove()
      URL.revokeObjectURL(address)
      done(printed)
    }
    const waitAtMost = (time, printed) => {
      clearTimeout(timer)
      timer = setTimeout(() => finish(printed), time)
    }
    const once = (target, name, run) => target.addEventListener(name, run, { once: true, signal: heard.signal })
    waitAtMost(longestShowing, false)
    frame.className = 'print-frame'
    frame.src = address
    frame.onload = () =>
      setTimeout(() => {
        try {
          once(frame.contentWindow, 'afterprint', () => finish(true))
          once(window, 'blur', () => {
            once(window, 'focus', () => finish(true))
            waitAtMost(longestPrinting, true)
          })
          waitAtMost(longestOpening, true)
          frame.contentWindow.print()
        } catch {
          finish(false)
        }
      }, 200) // the PDF viewer draws the first page after the frame has loaded
    document.body.appendChild(frame)
  })
}

async function bytesOf(job) {
  const answer = job.document_id && (await fetch(addressOf(job.document_id, 'content'), { credentials: 'same-origin' }))
  if (!answer?.ok) {
    throw new Error(t('The document {0} could not be fetched.', job.name))
  }
  return answer.arrayBuffer()
}

// Whether the server heard the call and will answer the same however often it is asked: not when it could not be reached,
// failed, was busy or in a clash, or wants the account logged in again, or its password or two-factor login seen to first.
const aboutTheAccount = ['password_change_required', 'two_factor_required']
const isFinal = (error) => error.status >= 400 && error.status < 500 && ![401, 408, 409, 429].includes(error.status) && !aboutTheAccount.includes(error.code)

// Says that the document was printed until the server has heard it, as it would be printed again otherwise. A refusal ends
// it too: another station has the document by now, or it is gone, as an earlier call was heard and only its answer lost.
// Nothing else is printed meanwhile, so `unheard` is told why it waits. Logged out, it asks nothing until somebody is logged in.
const pause = () => new Promise((done) => {
  setTimeout(done, tellAgainAfter)
})
const tellPrinted = (say, unheard) =>
  untilGiven(async () => {
    const refusal = await say('end_claim', true).then(() => null, (error) => error)
    if (!refusal || isFinal(refusal)) {
      return true
    }
    unheard(refusal.message)
    await untilGiven(async () => {
      await pause()
      return refusal.status !== 401 || Boolean(session.user)
    })
    return false
  })

// The printers that name the account logged in as their machine: [{ id, name }].
export async function findPrinters() {
  const uid = session.user ? session.user.uid : 0
  // asked once: the page asks again when the server refused one of them
  return (await api.model('ir.printer', 'search', { domain: [['station_user_id', '=', uid]], fields: ['name'] }, true)).records
}

// Prints the oldest document that waits for these printers and that no other station has: gives it, or null when there is
// none. The server keeps it for this station for two minutes, asked for again just before it is printed, as fetching it may
// have taken long. One that did not print is given back and waits a minute, so that those after it have their turn; what is
// thrown then says `unprinted`. `unheard` is told of each time the server could not be told that it was printed: the
// document's name, and why. What is thrown says `refused` when the server refuses the printers, all of them for one that was
// deleted or given to another account or company: which there are is to be read again (findPrinters).
export async function printNext(station, printers, { print = printPdf, unheard = () => {} } = {}) {
  if (!printers.length) {
    return null
  }
  const [id] = await api.call('ir.printer', printers, 'claim_job', [station], true).catch((error) => {
    throw Object.assign(error, { refused: Boolean(isFinal(error)) })
  })
  if (!id) {
    return null
  }
  const say = (method, ...rest) => api.call('ir.printer.job', [id], method, [station, ...rest], true)
  let job
  try {
    // asked once: the document just taken, printed at once and never shown again
    const { records: [taken] } = await api.model('ir.printer.job', 'read', { ids: [id], fields: ['name', 'document_id'] }, true)
    job = taken
    const bytes = await bytesOf(job)
    await say('renew_claim')
    if (!(await print(bytes))) {
      throw new Error(t('This browser did not print {0}; it is tried again. Use Chrome or Edge.', job.name))
    }
  } catch (error) {
    await say('end_claim', false).catch(() => {}) // not heard, or not this station's any more: the claim ends by itself
    throw Object.assign(error, { unprinted: true })
  }
  await tellPrinted(say, (why) => unheard(job.name, why))
  return job
}
