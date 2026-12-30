// What the database manager's screen asks of the server (src/databases/DatabaseManager.h). The pass the server gives for the master
// password is kept in this window alone and forgotten with it; the master password itself goes along with each change, and is not kept.
import { ApiError } from '../server/api.js'
import { untilGiven } from '../shared/in-turn.js'
import { t } from '../shared/texts.js'

const PLACE = '/api/databases'

// The piece of `size` bytes that comes after the first `received`: from where to where.
export const nextPiece = (size, received, piece) => [received, Math.min(size, received + piece)]

// The databases to draw: those there are, and the one being made, which the server does not list before it is ready. Work of
// another installation comes without a name.
export function withTheNewOne(databases, work) {
  const there = !work?.name || databases.some((database) => database.name === work.name)
  return there ? databases : [...databases, { name: work.name, state: 'working', size: null, address: '' }]
}

// Whether the work under way can be asked to stop: a backup on its way to the server is none yet, a removal cannot be undone, and
// what another installation does is its own.
export const canBeStopped = (work) => Boolean(work && work.going) && !['other', 'remove'].includes(work.what)

// When the server gives the work under way up at the latest, in words; empty where nothing limits it (limit_time_restore).
export function longestText(work) {
  const minutes = Math.ceil((Number(work?.longest) || 0) / 60)
  if (!minutes) {
    return ''
  }
  return minutes < 120 ? t('Given up after {0} minutes at the latest', minutes) : t('Given up after {0} hours at the latest', Math.round(minutes / 60))
}

// The web address of a database, as somebody who looks at `place` (window.location) opens it.
export const linkTo = (address, place) => (address ? `${place.protocol}//${address}${place.port ? `:${place.port}` : ''}/` : '')

// Lets the browser fetch a backup with a word good for once: a form of its own sends it, so that it is in no address, and the
// file goes to the disk as it comes. The page stays.
export function saveBackup(word, page = document) {
  const form = Object.assign(page.createElement('form'), { method: 'POST', action: `${PLACE}/fetch`, hidden: true })
  form.append(Object.assign(page.createElement('input'), { type: 'hidden', name: 'word', value: word }))
  page.body.append(form)
  form.submit()
  form.remove()
}

export function openManager(request = (...given) => fetch(...given)) {
  let pass = ''
  async function ask(path, body) {
    const bytes = body instanceof Blob
    let response
    try {
      response = await request(PLACE + path, {
        method: body === undefined ? 'GET' : 'POST',
        headers: { ...(pass ? { Authorization: `Bearer ${pass}` } : {}), ...(body === undefined ? {} : { 'Content-Type': bytes ? 'application/octet-stream' : 'application/json' }) },
        body: body === undefined || bytes ? body : JSON.stringify(body),
      })
    } catch {
      throw new ApiError('The server cannot be reached. Is "strata serve" running?', 0)
    }
    const data = await response.json().catch(() => ({}))
    if (!response.ok) {
      const error = data.error || {}
      throw new ApiError(error.message || `The server answered ${response.status}`, response.status, '', error.name || '', error.details || null)
    }
    return data
  }
  return {
    enter: async (password) => {
      ({ pass } = await ask('/enter', { password }))
    },
    list: () => ask(''),
    // A word that fetches the backup made last, once.
    backupWord: async () => (await ask('/word', {})).word,
    // Asks the work under way to stop, whichever server does it.
    stop: () => ask('/stop', {}),
    change: (what, body) => ask(`/${what}`, body),
    // Sends a backup piece by piece, and gives what it is called until it is brought back.
    send: async (file, tell) => {
      const { id, piece } = await ask('/upload', { size: file.size })
      const held = [0] // how much the server said it has, before each piece
      await untilGiven(async () => {
        const received = held.at(-1)
        if (received < file.size) {
          tell(received, file.size)
          const [from, to] = nextPiece(file.size, received, piece)
          held.push((await ask(`/upload/${id}/${from}`, file.slice(from, to))).received)
        }
        return held.at(-1) >= file.size
      })
      return id
    },
  }
}
