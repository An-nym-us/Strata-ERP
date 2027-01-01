// A form's save that is sent again by itself when no answer came, for another server to take it where one went away. It is kept once,
// however often it is sent: a save that makes records brings an id the server gave for it (new_id), any other says that it comes again.
// Where one was kept and the form has other values by now, the form is told, and keeps what was typed since.
import { api } from '../server/api.js'
import { untilGiven } from '../shared/in-turn.js'

const WAITS = [1000, 2000, 4000, 8000, 15000] // milliseconds before each further try

// The models of the new lines among the values of a save, that of the first one first.
export function modelsOfNewLines(values, fields) {
  return Object.keys(values).filter((name) => fields[name].type === 'one2many' && values[name].some(([command]) => command === 0)).map((name) => fields[name].model)
}

// The saves of one form, one at a time.
export function savesOfForm() {
  // { model, id: a promise, sent }: for the next save that makes a record of this model, until one went well. `sent`: the values, as
  // text, of a save that brought the id and may have been kept; '' once others brought it too, as which were kept is not known.
  let given = null
  let isUnsure = false // a save may have been kept that did not go well here
  let earlier = null // what refuses every further save, once one was kept that had other values
  let isOver = false // the form is gone

  // The id for a save that makes a record of `model`; null where none could be had, and then the next one to ask asks again.
  function askId(model) {
    if (!given || given.model !== model) {
      const asked = { model }
      asked.id = api.model(model, 'new_id', {}, true).then((got) => got.id, () => {
        given = given === asked ? null : given
        return null
      })
      given = asked
    }
    return given.id
  }

  // What was sent is done with, or what was typed was given up: the next save is another one.
  function forget() {
    given = null
    isUnsure = false
    earlier = null
  }

  // Notes that a save of these values which ended so may have been kept: no answer came, or the server failed as it kept it.
  function doubt(problem, values, broughtId) {
    if (problem.unanswered || problem.status === 500) {
      isUnsure = true
      if (broughtId && given) {
        const sent = JSON.stringify(values)
        given.sent = (given.sent ?? sent) === sent ? sent : ''
      }
    }
  }

  // A save of these values was answered: well, unless the id says that one with other values was kept in its place.
  function settle(got, values) {
    if (got.kept_before && given && given.sent !== undefined && given.sent !== JSON.stringify(values)) {
      earlier = Object.assign(new Error('an earlier save was kept'), { kept: got })
      throw earlier
    }
    forget()
    return got
  }

  // `made`: the models of what the save makes. The id it was given before counts for as long as it makes one of that model, or the
  // save that brought it may have been kept.
  // review: where that one was lost, and this one makes lines of other models alone, this one can be kept twice if no answer comes again
  async function send(model, action, body, made) {
    if (earlier) {
      throw earlier
    }
    const makes = given && (given.sent !== undefined || made.includes(given.model)) ? given.model : made[0]
    const id = makes ? await askId(makes) : null
    if (makes && !id) {
      return api.model(model, action, body)
    }
    const waits = [...WAITS]
    const answer = await untilGiven(async () => {
      const named = makes ? { save_id: action === 'create' ? id : { model: makes, id } } : {}
      const again = isUnsure && action === 'write' ? { again: true } : {}
      try {
        return { got: await api.model(model, action, { ...body, ...named, ...again }) }
      } catch (problem) {
        doubt(problem, body.values, Boolean(makes))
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
    return settle(answer.got, body.values)
  }

  // Nothing is sent again once the form is gone: whoever closed it is done with it.
  function stop() {
    isOver = true
  }
  return { askId, forget, isUnsure: () => isUnsure, send, stop }
}
