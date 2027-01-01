// What a form asks of its record, so that nothing is done twice where no answer came. Each request says which version of the record
// the form has read (its "stamp"), and the server does nothing where the record is another by now ("OutOfDate"). To a first try that
// means somebody else was quicker: it is sent once more for the version there is now. After a try no answer came to it may mean that
// this one was done: then it is sent no more, and the form reads the record again. A new record has no version: it brings an id the
// server gave for it (new_id), and after a try without an answer the server is only asked whether the record is there.
import { api } from '../server/api.js'
import { untilGiven } from '../shared/in-turn.js'

const WAITS = [1000, 2000, 4000, 8000, 15_000] // milliseconds before each further try
const LONGEST = 150_000 // milliseconds an answer is waited for: longer than the server works on one (two minutes)
const MOST_RENEWED = 5 // versions one request is sent for, where others save all the while

// An answer, or after LONGEST none.
export const askInTime = (model, action, body) => api.model(model, action, body, false, AbortSignal.timeout(LONGEST))

const pause = (wait) =>
  new Promise((done) => {
    setTimeout(done, wait)
  })

// Asks until an answer comes, or WAITS are over. `isOver()`: nobody waits for it any more.
export async function untilAnswered(ask, isOver) {
  const waits = [...WAITS]
  const { got } = await untilGiven(async () => {
    try {
      return { got: await ask() }
    } catch (problem) {
      if (!problem.unanswered || !waits.length) {
        throw problem
      }
      await pause(waits.shift())
      if (isOver()) {
        throw problem
      }
      return null
    }
  })
  return got
}

// The requests of one form about its record of `model`.
export function requestsOfForm(model) {
  let stamp // of the record as the form has read it; undefined where the server gave none
  let saveId // of a new record
  let doubt = '' // 'unanswered': something may have been done; 'unread': it was, and the form has not read the record since
  let sent = null // the values, as text, of what may have been done; '' where several had others
  let isOver = false // the form is gone

  // Asks for a change, and remembers it where it was done or may have been. A 503 says that nothing was.
  async function change(action, body) {
    const note = (how) => {
      const now = JSON.stringify(body.values)
      sent = sent === null || sent === now ? now : ''
      doubt = how
    }
    try {
      const got = await askInTime(model, action, body)
      note('unread')
      return got
    } catch (problem) {
      if (problem.status !== 503 && (problem.unanswered || problem.status >= 500)) {
        note('unanswered')
      }
      throw problem
    }
  }

  // Asks for something of the record with this id, as it was read.
  async function once(action, id, body = {}) {
    let renewed = 0
    const { got } = await untilGiven(async () => {
      try {
        return { got: await change(action, { ids: [id], ...body, ...(stamp ? { stamps: [stamp] } : {}) }) }
      } catch (problem) {
        const [now] = (problem.kind === 'OutOfDate' && problem.details.records) || []
        if (!now || doubt || renewed === MOST_RENEWED) {
          throw problem
        }
        renewed += 1
        stamp = now.stamp
        return null
      }
    })
    return got
  }

  // Makes the record, or finds the one that was made. Gives its id, null where it is not there after a try no answer came to:
  // then nothing is made until it is asked for once more.
  async function createOnce(body) {
    saveId ||= (await askInTime(model, 'new_id', {})).id
    if (!saveId || doubt !== 'unanswered') {
      return change('create', saveId ? { ...body, save_id: saveId } : body)
    }
    const got = await askInTime(model, 'create', { save_id: saveId })
    doubt = got.id ? 'unread' : ''
    return got
  }

  return {
    once,
    // What may have been done is sent again only where the server can tell that it was.
    create: (body) => untilAnswered(() => createOnce(body), () => isOver || (doubt !== '' && !saveId)),
    write: (id, body) => untilAnswered(() => once('write', id, body), () => isOver || (doubt !== '' && !stamp)),
    // The form has read the record: what it asks next is about this version. Gives whether that settles a doubt: a request that is
    // still under way for the version of before does nothing any more.
    see({ stamps: [now] = [] }) {
      const isSettled = doubt === 'unread' || (doubt !== '' && now !== stamp)
      if (isSettled) {
        doubt = ''
        sent = null
      }
      stamp = now
      return isSettled
    },
    isInDoubt: () => doubt !== '',
    wasSent: (values) => sent === JSON.stringify(values),
    // Nothing is sent again once the form is gone: whoever closed it is done with it.
    stop() {
      isOver = true
    },
  }
}
