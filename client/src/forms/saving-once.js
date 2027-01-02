// What a form asks of its record, so that nothing is done twice where no answer came. Each request says which version of the record
// the form has read (its "stamp"), and the server does nothing where the record is another by now ("OutOfDate"). To a first try that
// means somebody else was quicker: a save of plain fields is sent once more for the version there is now, as the server compares each
// of them with what the form showed. Anything else is not, for it cannot be compared: a button may have been pressed by somebody
// else, and lines changed. After a try no answer came to it may mean that this one was done: then it is sent no more, and the form
// reads the record again. A new record has no version: it brings an id the server gave for it (new_id), which makes one record.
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
  const end = Date.now() + LONGEST // where the connection hangs there is no further try: the person is told
  const { got } = await untilGiven(async () => {
    try {
      return { got: await ask() }
    } catch (problem) {
      if (!problem.unanswered || !waits.length || Date.now() >= end) {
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

// Whether all that is to be written can be compared with what the form showed: no lines and no links, which go as commands.
export const isComparable = (values) => !Object.values(values).some(Array.isArray)

// The requests of one form about its record of `model`.
export function requestsOfForm(model) {
  let version = {} // of the record as the form has read it: its `stamp`, none where the server gave none, and when it was written (`write_date`)
  let saveId // of a new record
  let doubt = '' // 'unanswered': something may have been done; 'unread': it was, and the form has not read the record since
  let sent = new Map() // each value of what may have been done, as text, by its field; '' where not every try had the same
  let isOver = false // the form is gone
  const setVersion = (now) => {
    version = now
  }
  const setSaveId = ({ id }) => {
    saveId = id
  }
  const setDoubt = (how) => {
    doubt = how
  }

  // Asks for a change, and remembers it where it was done or may have been. A 503 says that nothing was.
  async function change(action, body) {
    const note = (how) => {
      const now = new Map(Object.entries(body.values || {}).map(([name, value]) => [name, JSON.stringify(value)]))
      const names = [...new Set([...sent.keys(), ...now.keys()])]
      sent = doubt ? new Map(names.map((name) => [name, sent.get(name) === now.get(name) ? now.get(name) : ''])) : now
      setDoubt(how)
    }
    try {
      const got = await askInTime(model, action, body)
      if (got.kept_before) { // by an earlier try, with the values of that one
        setDoubt('unread')
      } else {
        note('unread')
      }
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
        return { got: await change(action, { ids: [id], ...body, ...(version.stamp ? { stamps: [version.stamp] } : {}) }) }
      } catch (problem) {
        const [now] = (problem.kind === 'OutOfDate' && problem.details.records) || []
        if (!now || doubt) {
          throw problem
        }
        setVersion(now) // the person is told of it, and what they ask after that is about this one
        if (action !== 'write' || !isComparable(body.values) || renewed === MOST_RENEWED) {
          throw problem
        }
        renewed += 1
        return null
      }
    })
    return got
  }

  // Makes the record, or finds the one an earlier try made (`kept_before`). Gives its id.
  async function createOnce(body) {
    if (!saveId) {
      setSaveId(await askInTime(model, 'new_id', {}))
    }
    return change('create', saveId ? { ...body, save_id: saveId } : body)
  }

  return {
    once,
    // What may have been done is sent again only where the server can tell that it was.
    create: (body) => untilAnswered(() => createOnce(body), () => isOver || (doubt !== '' && !saveId)),
    write: (id, body) => untilAnswered(() => once('write', id, body), () => isOver || (doubt !== '' && !version.stamp)),
    // The form has read the record: what it asks next is about this version. Gives whether that settles a doubt: a request that is
    // still under way for the version of before does nothing any more.
    see({ stamps: [stamp] = [], records: [now] }) {
      const isSettled = doubt === 'unread' || (doubt !== '' && stamp !== version.stamp)
      if (isSettled) {
        doubt = ''
        sent = new Map()
      }
      version = { stamp, write_date: now?.write_date }
      return isSettled
    },
    isInDoubt: () => doubt !== '',
    isUnanswered: () => doubt === 'unanswered',
    // The fields of what may have been done, and whether all of it is in these values, and nothing else is.
    sentFields: () => [...sent.keys()],
    wasSent: (values) => sent.size === Object.keys(values).length && Object.entries(values).every(([name, value]) => sent.get(name) === JSON.stringify(value)),
    // Whether the record, as it is `now`, was written since the version the form asked about. A new stamp alone does not say so.
    isWrittenSince: (now) => Boolean(now.write_date) && now.write_date !== version.write_date,
    // Nothing is sent again once the form is gone: whoever closed it is done with it.
    stop() {
      isOver = true
    },
  }
}
