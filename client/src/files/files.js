// Files on records: sending one to the server piece by piece, going on where it stopped when the
// connection breaks, with a small copy of a picture made here; and how a file is shown.
import { reactive } from 'vue'

import { ApiError, api } from '../server/api.js'
import { formatNumber } from '../server/moments.js'
import { firstInTurn, untilGiven } from '../shared/in-turn.js'
import { state } from '../shared/store.js'
import { problemText, t } from '../shared/texts.js'

const FIRST_PIECE = 256 * 1024 // a piece grows while they go quickly, so that a slow line still shows it moving
const QUICK = 700 // milliseconds
export const SMALL_SIDE = 512// the longer side of a small copy, in pixels
const MOST_SMALL = 400 * 1024 // what the server takes
const WAITS = [1000, 2000, 4000, 8000, 15000, 30000] // after the connection broke, until it is tried again
const MOST_AT_ONCE = 3

const pause = (ms) => new Promise((done) => {
  setTimeout(done, ms)
})

// ---- how a file is shown --------------------------------------------------------------------

export const addressOf = (file, what = 'show') => `/api/files/${file.id}/${what}`

// What it is, for its drawing and for the viewer: 'picture', 'video', 'sound', 'pdf', 'text' or 'other'.
export function sortOf(file) {
  const kind = (file && file.kind) || ''
  if (kind.startsWith('image/')) {
    return 'picture'
  }
  if (kind.startsWith('video/')) {
    return 'video'
  }
  if (kind.startsWith('audio/')) {
    return 'sound'
  }
  return kind === 'application/pdf' ? 'pdf' : kind.startsWith('text/') ? 'text' : 'other'
}

// "PDF", "DOCX": the end of its name, four letters at the most.
export function endingOf(name) {
  const at = (name || '').lastIndexOf('.')
  return at > 0 ? name.slice(at + 1, at + 5).toUpperCase() : ''
}

// 1536 -> "1.5 KB"
export function sizeText(bytes) {
  const steps = ['B', 'KB', 'MB', 'GB']
  let at = 0
  let size = bytes || 0
  while (size >= 1024 && at < steps.length - 1) {
    size /= 1024
    at += 1
  }
  return `${formatNumber(size, at && size < 10 ? 1 : 0)} ${steps[at]}`
}

// Shows files over the screen, starting with the one at `at`.
export const look = (files, at = 0) => (state.viewing = { files, at })

// ---- sending one ----------------------------------------------------------------------------

// The size a picture of `width` by `height` is drawn at so that its longer side is `most` at the most.
export function fitted(width, height, most = SMALL_SIDE) {
  const scale = Math.min(1, most / Math.max(width, height, 1))
  return [Math.max(1, Math.round(width * scale)), Math.max(1, Math.round(height * scale))]
}

// The small copy of a picture, or nothing where the browser cannot read it or it is small already.
async function smallCopy(file) {
  if (!file.type.startsWith('image/') || typeof createImageBitmap === 'undefined') {
    return null
  }
  let picture
  try {
    picture = await createImageBitmap(file)
  } catch {
    return null
  }
  const [width, height] = fitted(picture.width, picture.height)
  if (width === picture.width && file.size <= MOST_SMALL) {
    picture.close()
    return null
  }
  const canvas = Object.assign(document.createElement('canvas'), { width, height })
  canvas.getContext('2d').drawImage(picture, 0, 0, width, height)
  picture.close()
  // The best that is small enough, and only as many made as that takes.
  const kinds = [['image/webp', 0.82], ['image/jpeg', 0.8], ['image/jpeg', 0.5]]
  const smallAs = async ([kind, quality]) => {
    const small = await new Promise((done) => {
      canvas.toBlob(done, kind, quality)
    })
    return small && small.size <= MOST_SMALL ? small : null
  }
  return (await firstInTurn(kinds, smallAs)) || null
}

// Runs `work`, and again after a while when the server could not be reached; `turn`: how often it was tried already.
async function patiently(work, job, turn = 0) {
  try {
    return await work()
  } catch (failure) {
    if (failure.status || turn >= WAITS.length || job.stopped) {
      throw failure
    }
  }
  Object.assign(job, { waiting: true })
  await pause(WAITS[turn])
  Object.assign(job, { waiting: false })
  return patiently(work, job, turn + 1)
}

// Sends the piece of the file `id` that begins at `at`. The answer to a piece may be what got lost: the server says how much it has.
const sendPiece = (id, at, piece) =>
  api.sendPiece(id, at, piece).catch((failure) => {
    if (failure.status !== 409) {
      throw failure
    }
    return api.file(id)
  })

// Sends a file and gives what the server knows of it: { id, name, kind, size, small }. `job` is told
// how far it is (`sent`), and may stop it (`stopped`).
export async function sendFile(file, job) {
  const begun = await patiently(() => api.beginFile(file.name, file.size), job)
  const going = { known: begun, piece: Math.min(FIRST_PIECE, begun.piece) } // what the server has of it, and how much goes at once
  // Sends what comes next; gives what the server knows of the file once it has all of it.
  const sendNext = async () => {
    const { known, piece } = going
    if (known.ready) {
      return known
    }
    if (job.stopped) {
      throw new ApiError(t('Stopped'), 0)
    }
    const at = known.received
    const began = Date.now()
    const now = await patiently(() => sendPiece(begun.id, at, file.slice(at, at + piece)), job)
    Object.assign(job, { sent: now.received })
    Object.assign(going, { known: now, piece: Date.now() - began < QUICK ? Math.min(piece * 2, begun.piece) : piece })
    return null
  }
  const known = await untilGiven(sendNext)
  const small = await smallCopy(file)
  return small ? patiently(() => api.sendSmall(begun.id, small), job).catch(() => known) : known
}

// The files being added in one place of a screen. `keep(file)` is told of each one that arrived.
// `jobs` are shown while they go: { key, name, size, sent, waiting, problem }.
export function useAdding(keep) {
  const jobs = reactive([])
  let next = 1
  const drop = (job) => {
    job.stopped = true
    const at = jobs.indexOf(job)
    if (at >= 0) {
      jobs.splice(at, 1)
    }
  }
  const run = async (job) => {
    job.problem = ''
    job.going = true
    try {
      const known = await sendFile(job.file, job)
      if (!job.stopped) {
        await keep({ id: known.id, name: known.name, kind: known.kind, size: known.size, small: known.small })
      }
      drop(job)
    } catch (failure) {
      job.problem = problemText(failure)
    }
    job.going = false
  }
  function start() {
    const free = MOST_AT_ONCE - jobs.filter((job) => job.going).length
    jobs.filter((job) => !job.going && !job.problem && !job.stopped).slice(0, Math.max(0, free)).forEach((job) => (job.done = run(job).then(start)))
  }
  const add = (files) => {
    for (const file of files || []) {
      jobs.push({ key: next, file, name: file.name, size: file.size, sent: 0, going: false, waiting: false, stopped: false, problem: '', done: null })
      next += 1
    }
    start()
  }
  const again = (job) => {
    job.problem = ''
    start()
  }
  // Until nothing is on its way any more: whether all of them arrived.
  const settled = async () => {
    await untilGiven(async () => {
      await Promise.all(jobs.map((job) => job.done))
      return !jobs.some((job) => job.going) // one that ended may have let the next one begin
    })
    return jobs.length === 0
  }
  return { jobs, add, again, drop, settled }
}

// Files dragged over a place: `over` while they are, and what is done with them when they are let go.
export function useDropping(take) {
  const drag = reactive({ over: false })
  const holds = (event) => [...(event.dataTransfer ? event.dataTransfer.types : [])].includes('Files')
  return {
    drag,
    enter: (event) => holds(event) && (event.preventDefault(), (drag.over = true)),
    leave: (event) => event.currentTarget.contains(event.relatedTarget) || (drag.over = false),
    let: (event) => {
      if (holds(event)) {
        event.preventDefault()
        drag.over = false
        take([...event.dataTransfer.files])
      }
    },
  }
}

export const hasCamera = () => Boolean(navigator.mediaDevices && navigator.mediaDevices.getUserMedia)
