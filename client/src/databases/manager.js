// What the database manager's screen asks of the server (src/databases/DatabaseManager.h). The pass the server gives for the master
// password is kept in this window alone and forgotten with it; the master password itself goes along with each change, and is not kept.
import { ApiError } from '../server/api.js'

const PLACE = '/api/databases'

// The piece of `size` bytes that comes after the first `received`: from where to where.
export const nextPiece = (size, received, piece) => [received, Math.min(size, received + piece)]

// The databases to draw: those there are, and the one being made, which the server does not list before it is ready.
export function withTheNewOne(databases, work) {
  const there = !work || databases.some((database) => database.name === work.name)
  return there ? databases : [...databases, { name: work.name, state: 'working', size: null, address: '' }]
}

// The web address of a database, as somebody who looks at `place` (window.location) opens it.
export const linkTo = (address, place) => (address ? `${place.protocol}//${address}${place.port ? `:${place.port}` : ''}/` : '')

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
      pass = (await ask('/enter', { password })).pass
    },
    list: () => ask(''),
    change: (what, body) => ask(`/${what}`, body),
    // Sends a backup piece by piece, and gives what it is called until it is brought back.
    send: async (file, tell) => {
      const { id, piece } = await ask('/upload', { size: file.size })
      let received = 0
      while (received < file.size) {
        tell(received, file.size)
        const [from, to] = nextPiece(file.size, received, piece)
        received = (await ask(`/upload/${id}/${from}`, file.slice(from, to))).received
      }
      return id
    },
  }
}
