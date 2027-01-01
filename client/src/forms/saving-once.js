// A form's save that is sent again by itself when no answer came, for another server to take it where one went away, or only that there
// is none now (503), or that the server lost the database meanwhile ("connection_lost"). It is kept once, however often it is sent: a save that makes records brings an id the server gave for it (new_id),
// any other says that it comes again.
// What was sent is remembered until the form was read again: until then it holds what may be kept already. Where one save was kept and
// the form has other values by now, the form is told, and keeps what was typed since.
import { api } from '../server/api.js'
import { untilGiven } from '../shared/in-turn.js'

const WAITS = [1000, 2000, 4000, 8000, 15000] // milliseconds before each further try

// The models of the new lines among the values of a save, that of the first one first.
export function modelsOfNewLines(values, fields) {
  return Object.keys(values).filter((name) => fields[name].type === 'one2many' && values[name].some(([command]) => command === 0)).map((name) => fields[name].model)
}

// The places the values of a save speak of: its fields, and the cells of lines that are there, as "<field> <line> <cell>".
function placesIn(values) {
  const cells = ([name, value]) => (Array.isArray(value) ? value : []).filter((one) => Array.isArray(one) && one[0] === 1).flatMap(([, id, cell]) => Object.keys(cell).map((key) => `${name} ${id} ${key}`))
  return Object.entries(values).flatMap((entry) => [entry[0], ...cells(entry)])
}

// The saves of one form, one at a time.
export function savesOfForm() {
  // [{ model, id: a promise, problem: why there is none, sent }], one for each model at the most. `sent`: the values, as text, of a
  // save that brought the id and may have been kept; '' once others brought it too, as which were kept is not known.
  let given = []
  let places = null // a Set: what the saves that may have been kept spoke of; null while there is none
  let kept = null // { got, values }: a save that made something and was kept; values null: others than the form has
  let isOver = false // the form is gone

  // The id for a save that makes a record of `model`. Where none could be had, the next one to ask asks again.
  function askId(model) {
    const there = given.find((one) => one.model === model)
    if (there) {
      return there
    }
    const asked = { model }
    asked.id = api.model(model, 'new_id', {}, true).then((got) => got.id, (problem) => {
      asked.problem = problem
      given = given.filter((one) => one !== asked)
      return null
    })
    given = [...given, asked]
    return asked
  }

  // The form was read again and shows what was kept: the next save is another one.
  function forget() {
    given = []
    places = null
    kept = null
  }

  // Notes that a save of these values was kept, or may have been.
  function remember(brought, values) {
    places = new Set([...(places || []), ...placesIn(values)])
    const now = JSON.stringify(values)
    brought.forEach((one) => Object.assign(one, { sent: (one.sent ?? now) === now ? now : '' }))
  }

  const otherKept = () => Object.assign(new Error('an earlier save was kept'), { kept: kept.got })

  // A save of these values was answered: well, unless it was kept before and every id that is there came with other values too.
  function settle(got, brought, values, makes) {
    const now = JSON.stringify(values)
    const found = got.kept_models ? brought.filter((one) => got.kept_models.includes(one.model)) : brought
    if (got.kept_before && !found.some((one) => (one.sent ?? now) === now)) {
      kept = { got, values: null }
      throw otherKept()
    }
    remember(brought, values)
    kept = makes ? { got, values: now } : null
    return got
  }

  // `made`: the models of what the save makes. It brings an id for each of them, which it uses itself and can so be sent again, and
  // beside them those of all earlier saves that may have been kept: of saves that share a model, whichever comes second finds an id
  // of the other, does nothing and says so. What stays: an earlier save that shares no model with the later one and arrives after it
  // is carried out, so lines that were taken out since come back, and its cells and lists of records take the place of the later ones.
  async function send(model, action, body, made) {
    if (kept) {
      if (kept.values !== JSON.stringify(body.values)) {
        throw otherKept()
      }
      return kept.got
    }
    const own = made.map(askId)
    const brought = given.filter((one) => own.includes(one) || one.sent !== undefined)
    const ids = await Promise.all(brought.map((one) => one.id))
    const problems = own.map((one) => one.problem).filter(Boolean)
    const passing = problems.find((one) => one.unanswered || one.status === 429 || one.status >= 500) // no server, or one that is busy or failed
    if (passing) {
      throw passing // and nothing is sent: without an id it could be kept twice
    }
    const named = brought.map((one, at) => ({ model: one.model, id: ids[at] })).filter(({ id }) => id)
    const saveId = named.length ? { save_id: action === 'create' ? named[0].id : named } : {}
    const waits = problems.length ? [] : [...WAITS]
    const answer = await untilGiven(async () => {
      const again = places && action === 'write' ? { again: true } : {}
      try {
        return { got: await api.model(model, action, { ...body, ...saveId, ...again }) }
      } catch (problem) {
        if (problem.unanswered || problem.status >= 500) { // no answer came, or the server failed, maybe after it was kept (507)
          remember(brought, body.values)
        }
        if (!problem.unanswered || !waits.length) {
          throw problem
        }
        await new Promise((done) => {
          setTimeout(done, waits.shift())
        })
        if (isOver) {
          throw problem
        }
      }
      return null
    })
    return settle(answer.got, brought, body.values, made.length > 0)
  }

  // Nothing is sent again once the form is gone: whoever closed it is done with it.
  function stop() {
    isOver = true
  }
  return {
    askId,
    forget,
    isMade: () => Boolean(kept && kept.values !== null && kept.got.id), // a new record was made, and the form has not read it yet
    isUnread: () => places !== null, // something was sent that the form does not show as it was kept, if it was
    send,
    stop,
    wasSent: (...place) => Boolean(places && places.has(place.join(' '))),
  }
}
