// A form's save that is sent again by itself when no answer came, for another server to take it where one went away. It is kept once,
// however often it is sent: a save that makes records brings an id the server gave for it (new_id), any other says that it comes again.
import { api } from '../server/api.js'
import { untilGiven } from '../shared/in-turn.js'

const WAITS = [1000, 2000, 4000, 8000, 15000] // milliseconds before each further try

// The models of the new lines among the values of a save, that of the first one first.
export function modelsOfNewLines(values, fields) {
  return Object.keys(values).filter((name) => fields[name].type === 'one2many' && values[name].some(([command]) => command === 0)).map((name) => fields[name].model)
}

// The saves of one form, one at a time.
export function savesOfForm() {
  let given = null // { model, id: a promise }: for the next save that makes a record of this model, until one went well
  let isUnsure = false // no answer came to the last save: it may have been kept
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
  }

  // `made`: the models of what the save makes. The id it was given before counts for as long as it makes one of that model.
  async function send(model, action, body, made) {
    const makes = given && made.includes(given.model) ? given.model : made[0]
    const id = makes ? await askId(makes) : null
    if (makes && !id) {
      return api.model(model, action, body)
    }
    const waits = [...WAITS]
    const answer = await untilGiven(async () => {
      const again = makes ? { save_id: action === 'create' ? id : { model: makes, id } } : isUnsure ? { again: true } : {}
      try {
        return { got: await api.model(model, action, { ...body, ...again }) }
      } catch (problem) {
        isUnsure ||= Boolean(problem.unanswered)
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
    forget()
    return answer.got
  }

  // Nothing is sent again once the form is gone: whoever closed it is done with it.
  function stop() {
    isOver = true
  }
  return { askId, forget, send, stop }
}
