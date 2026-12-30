// Screens that follow what others save, by themselves. Whatever is drawn from the server asks its questions with `ask` of
// useLive() (views get it from useSearch) and says how to read itself again; nothing else in a view knows of this. Here the
// questions of all that is on screen are sent to the server every second or so, which answers those that have another answer
// now. The screen then reads itself again from these answers, without asking for them, and what is new in it lights up.
import { getCurrentInstance, onBeforeUnmount, reactive } from 'vue'

import { api, session } from './api.js'

const MOST = 60 // questions the server takes at once
const LIT = 2500 // how long what is new stands out, in milliseconds
const USED = 4000 // a screen counts as in use this long after the person did something
const AWAY = 5000 // between two tries while the server cannot be reached

const screens = new Set()
let touched = 0 // when the person last did something

const neverSaid = () => {
  throw new Error('A screen asks for what is followed, and never said how it reads itself again (follow).')
}
const copy = (value) => JSON.parse(JSON.stringify(value))

// What is new in an answer that shows records: `changed`, the ids of those that read differently; `fresh`, of those that were not
// there; `moved`, whether the rows are others, or in another order. An answer without records (a total) has nothing of it.
export function newsOf(before, now) {
  const rows = (answer) => (answer && answer.records) || []
  const old = new Map(rows(before).map((record) => [record.id, JSON.stringify(record)]))
  const fresh = rows(now).filter((record) => !old.has(record.id)).map((record) => record.id)
  const changed = rows(now).filter((record) => old.has(record.id) && old.get(record.id) !== JSON.stringify(record)).map((record) => record.id)
  return { fresh, changed, moved: rows(before).map((record) => record.id).join() !== rows(now).map((record) => record.id).join() }
}

// Gives { ask, begin, overtake, follow, show, state, stop }. `follow(reload, options)` says how the screen follows what others save:
// `reload(true)` reads it again where it stands, nothing said, and `options` are:
//   busy()      the person is in the middle of something a reload would disturb (typing in a row, dragging a card)
//   atOnce      shown also while the screen is in use: nothing in it is pressed by its place
//   records()   the records the screen holds: those that changed do so in place while the rest waits
//   news(them)  instead of reading again: the new answers, [{ model, action, body, answer, before, mine }] (a form asks first)
//   open()      the record the screen is about, { model, id }, or null: who else has it open is in `others`
// `begin()` is called where reading starts: what was asked before is no longer on the screen. `overtake()`: nor is any answer
// that is still on its way waited for (another search was typed), so that few are under way at once.
// `state`: { waiting, others, lit }: how many new records of others wait to be shown (null for nothing, 0 for other changes of
// theirs), who else is there, and the ids that light up. What the person changed themselves (the server says so: `mine`) is
// never offered to them: it shows at once, or once they are done with what they are in the middle of.
export function useLive() {
  const state = reactive({ waiting: null, others: [], lit: new Set() })
  const screen = { reload: neverSaid, options: {}, state, questions: new Map(), held: null, following: 0, fresh: new Set(), later: false }
  const begin = () => {
    screen.held = screen.following ? screen.questions : null // following: how many times it is read again by itself at this moment
    screen.questions = new Map()
    screen.fresh = new Set()
    screen.later = false
    state.waiting = null
  }
  let underWay = new AbortController()
  const overtake = () => {
    underWay.abort()
    underWay = new AbortController()
  }
  // Asks as api.model does, for what stays on the screen.
  const ask = async (model, action, body, quiet) => {
    if (screen.reload === neverSaid) {
      neverSaid() // at its first question: otherwise it would only be seen once somebody else saves something
    }
    const key = JSON.stringify([model, action, body])
    const known = screen.following && screen.held && screen.held.get(key)
    const {questions} = screen
    if (known) {
      questions.set(key, known)
      return copy(known.answer)
    }
    const { live, ...answer } = await api.model(model, action, { ...body, live: true }, quiet || screen.following > 0, underWay.signal)
    if (live) {
      questions.set(key, { model, action, body: api.bodyOf(action, body), basis: live, answer: copy(answer) })
    }
    return answer
  }
  const light = (ids) => {
    ids.forEach((id) => state.lit.add(id))
    setTimeout(() => ids.forEach((id) => state.lit.delete(id)), LIT)
  }
  const countReading = (by) => {
    screen.following += by
  }
  const show = async (lit = [...screen.fresh]) => {
    countReading(1)
    try {
      await screen.reload(true)
    } finally {
      countReading(-1)
    }
    light(lit)
  }
  // Puts what changed into the records that stay where they are. Gives the ids of those that were not so already.
  const patch = (answers) => {
    const { options } = screen
    const held = options.records ? options.records() : []
    const now = new Map(answers.flatMap(({ answer }) => (answer && answer.records) || []).map((record) => [record.id, record]))
    const other = held.filter((record) => record && now.has(record.id) && Object.entries(now.get(record.id)).some(([name, value]) => JSON.stringify(record[name]) !== JSON.stringify(value)))
    other.forEach((record) => Object.assign(record, copy(now.get(record.id))))
    return other.map((record) => record.id)
  }
  const isBusy = () => Boolean(screen.options.busy && screen.options.busy())
  const inUse = () => isBusy() || (!screen.options.atOnce && Date.now() - touched < USED)
  // Some of its questions have other answers now.
  screen.take = async (answers) => {
    const { options } = screen
    if (options.news) {
      options.news(answers)
      return
    }
    const news = answers.map(({ before, answer }) => newsOf(before, answer))
    const held = new Set(options.records ? options.records().filter(Boolean).map((record) => record.id) : [])
    const fresh = news.flatMap((one) => one.fresh).filter((id) => !held.has(id)) // not those the person just put there
    const changed = options.records ? patch(answers) : news.flatMap((one) => one.changed)
    // Reading again would also show what waits: so, while it waits, a change that moves nothing waits too, in place (324).
    const ofOthers = news.filter((one, at) => !answers[at].mine)
    const offered = ofOthers.some((one) => one.moved) || (screen.fresh.size > 0 && ofOthers.length > 0)
    if (!isBusy() && !(offered && inUse())) {
      await show([...changed, ...fresh, ...screen.fresh])
      return
    }
    light(changed)
    if (offered) {
      ofOthers.flatMap((one) => one.fresh).filter((id) => fresh.includes(id)).forEach((id) => screen.fresh.add(id))
      state.waiting = screen.fresh.size
    } else {
      screen.later = true
    }
  }
  // Put down: what waited comes by itself.
  screen.settle = () => ((state.waiting !== null && !inUse()) || (state.waiting === null && screen.later && !isBusy()) ? show() : undefined)
  screens.add(screen)
  if (getCurrentInstance()) {
    onBeforeUnmount(() => screens.delete(screen))
  }
  // review: a screen says how it is read again at the end of its setup (follow), once everything it uses is there, and no longer
  // where it begins: a new screen that forgets it, or asks before it, is told so at its first question
  const follow = (reload, options = {}) => Object.assign(screen, { reload, options })
  return { ask, begin, overtake, follow, show: () => show(), state, stop: () => screens.delete(screen) }
}

// Sends the questions of all that is on screen, `from` one of them on where there are more than fit. Gives how long to wait
// before the next time, and null once the server says that the settings have this off.
let from = 0
const goOn = (count) => {
  from = count > MOST ? from + MOST : 0
}
let views = null // what the screens are drawn by (keepFollowing)
export async function lookOnce() {
  const all = [...screens].filter((screen) => !(screen.options.skip && screen.options.skip())).flatMap((screen) => [...screen.questions].map(([key, question]) => ({ screen, key, question, questions: screen.questions })))
  const about = [...screens].find((screen) => screen.options.open && screen.options.open())
  if (!all.length && !about) {
    return 1000
  }
  from = from < all.length ? from : 0
  const sent = all.slice(from, from + MOST)
  const got = await api.live({ ...(views && views.mark ? { screens: views.mark } : {}), ...(about ? { open: about.options.open() } : {}), questions: sent.map(({ question: { model, action, body, basis } }) => ({ model, action, body, basis })) })
  if (got.off) {
    return null
  }
  if (got.later) {
    return got.wait // too many look at this moment
  }
  goOn(all.length)
  if (about && JSON.stringify(about.state.others) !== JSON.stringify(got.others)) {
    about.state.others = got.others
  }
  if (views && got.screens) {
    views.mark = got.screens
    await (got.screens_new && views.changed())
    views.settle()
  }
  const news = new Map()
  sent.forEach(({ screen, key, question, questions }, at) => {
    const { basis, answer, gone, mine } = got.answers[at]
    if (questions !== screen.questions || questions.get(key) !== question || (screen.options.skip && screen.options.skip())) {
      return // the screen asks something else by now
    }
    if (gone) {
      questions.delete(key)
    } else {
      question.basis = basis
    }
    if (gone || answer) {
      news.set(screen, [...(news.get(screen) || []), { ...question, before: question.answer, answer: answer || null, mine: Boolean(mine) }])
      question.answer = answer
    }
  })
  await Promise.all([...news].map(([screen, answers]) => screen.take(answers)))
  screens.forEach((screen) => screen.settle())
  return got.wait
}

// Begins following, for whoever is logged in; `stop` ends it. `drawnBy`: what the screens are drawn by, their views, which change
// more seldom: { mark, changed(), settle() }, `mark` going with every look and `changed` called when the server has another.
export function keepFollowing(drawnBy = null) {
  views = drawnBy
  let timer = null
  let running = 0
  const touch = () => (touched = Date.now())
  const uses = ['pointerdown', 'pointermove', 'keydown', 'wheel']
  const round = async (mine) => {
    let wait = AWAY
    if (document.visibilityState === 'visible' && session.user && !session.user.must_change_password && !session.user.must_set_up_two_factor) {
      wait = await lookOnce().catch(() => AWAY) // the server is away, or the person logged out meanwhile
    }
    if (mine === running && wait !== null) {
      timer = setTimeout(() => round(mine), wait)
    }
  }
  const again = () => {
    clearTimeout(timer)
    running += 1
    return round(running)
  }
  const back = () => document.visibilityState === 'visible' && again()
  return {
    start: () => {
      uses.forEach((name) => window.addEventListener(name, touch, { passive: true, capture: true }))
      document.addEventListener('visibilitychange', back)
      return again()
    },
    stop: () => {
      uses.forEach((name) => window.removeEventListener(name, touch, { capture: true }))
      document.removeEventListener('visibilitychange', back)
      clearTimeout(timer)
      running += 1
    },
  }
}
