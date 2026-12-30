// Moves in the tree of an automation: a flow holds steps in a list, and a question holds two lists of its own. Nothing here draws,
// and no flow is changed in place: every move gives another one, or null where it cannot be. The server counts the same (Flow.h).
export const MOST_STEPS = 40
export const DEEPEST = 4 // questions within questions
export const MOST_FIELDS = 20 // that one step changes
export const MOST_TOLD = 5
export const MOST_RULES = 50 // their parts, as the database is asked
export const ANSWERS = ['yes', 'no']

const isQuestion = (step) => step.do === 'ask'
// The name of a list of steps: "" for the flow's own, "k3f9 yes" for what is done after an answer.
export const listOf = (id, answer) => `${id} ${answer}`

// Every step in the order it is read, as the server numbers them: [{ step, list, at, depth }]. `depth`: how many questions it stands in.
export function stepsIn(steps, list = '', depth = 0) {
  return steps.flatMap((step, at) => [{ step, list, at, depth }, ...(isQuestion(step) ? ANSWERS.flatMap((answer) => stepsIn(step[answer], listOf(step.id, answer), depth + 1)) : [])])
}
export const placeOf = (flow, id) => stepsIn(flow.steps).find((one) => one.step.id === id) || null
export const numberOf = (flow, id) => stepsIn(flow.steps).findIndex((one) => one.step.id === id) + 1

// How many questions stand within each other in this step, itself counted.
const heightOf = (step) => (isQuestion(step) ? 1 + Math.max(0, ...ANSWERS.flatMap((answer) => step[answer].map(heightOf))) : 0)

// The flow with `work(steps)` in the place of one of its lists.
function withList(flow, list, work) {
  const within = (steps, name) =>
    (name === list ? work(steps) : steps).map((step) => (isQuestion(step) ? { ...step, ...Object.fromEntries(ANSWERS.map((answer) => [answer, within(step[answer], listOf(step.id, answer))])) } : step))
  return { ...flow, steps: within(flow.steps, '') }
}
// All lists, with how many questions each stands in: { "": { steps, depth: 0 }, "k3f9 yes": ... }.
const listsOf = (flow) => ({ '': { steps: flow.steps, depth: 0 }, ...Object.fromEntries(stepsIn(flow.steps).filter(({ step }) => isQuestion(step)).flatMap(({ step, depth }) => ANSWERS.map((answer) => [listOf(step.id, answer), { steps: step[answer], depth: depth + 1 }]))) })

// Whether a step can stand at a place, { list, at }: at most so many steps and questions, and nothing after the one everything ends at.
export function fits(flow, step, { list, at }) {
  const target = listsOf(flow)[list]
  return (
    Boolean(target) &&
    stepsIn(flow.steps).length + stepsIn([step]).length <= MOST_STEPS &&
    target.depth + heightOf(step) <= DEEPEST &&
    target.steps[at - 1]?.do !== 'stop' &&
    (step.do !== 'stop' || at >= target.steps.length)
  )
}
export const put = (flow, step, place) => (fits(flow, step, place) ? withList(flow, place.list, (steps) => steps.toSpliced(place.at, 0, step)) : null)

export const takeOut = (flow, id) => {
  const place = placeOf(flow, id)
  return place ? withList(flow, place.list, (steps) => steps.toSpliced(place.at, 1)) : flow
}

// Moves a step to a place counted as the flow stands now. The same flow where it stays where it is; null where it cannot stand, in
// itself above all.
export function moved(flow, id, place) {
  const from = placeOf(flow, id)
  const isSameList = place.list === from.list
  if (isSameList && (place.at === from.at || place.at === from.at + 1)) {
    return flow
  }
  return put(takeOut(flow, id), from.step, { list: place.list, at: isSameList && place.at > from.at ? place.at - 1 : place.at })
}

export const changed = (flow, id, more) => {
  const { list } = placeOf(flow, id)
  return withList(flow, list, (steps) => steps.map((step) => (step.id === id ? { ...step, ...more } : step)))
}

// Every place there is, in the order they are read.
function placesIn(steps, list = '') {
  return [{ list, at: 0 }, ...steps.flatMap((step, at) => [...(isQuestion(step) ? ANSWERS.flatMap((answer) => placesIn(step[answer], listOf(step.id, answer))) : []), { list, at: at + 1 }])]
}
// Moves a step one place up or down, into the answers of a question and out of them again; null where there is none.
export function stepped(flow, id, isDown) {
  const places = placesIn(flow.steps).map((place) => moved(flow, id, place))
  const here = places.map((made, at) => (made === flow ? at : -1)).filter((at) => at >= 0)
  const onward = isDown ? places.slice(here.at(-1) + 1) : places.slice(0, here[0]).reverse()
  return onward.find(Boolean) || null
}

// Where a new step goes that was clicked, not dragged: behind the one that is picked, or else to the end; null where there is no room.
export function placeFor(flow, step, picked) {
  const beside = placeOf(flow, picked)
  const lists = listsOf(flow)
  const list = beside?.list || ''
  const wanted = [...(beside ? [{ list, at: beside.at + 1 }] : []), ...[list, ''].map((name) => ({ list: name, at: lists[name].steps.length }))]
  return wanted.find((place) => fits(flow, step, place)) || null
}

export const newId = () => `s${Math.random().toString(36).slice(2, 10)}`
const BEGUN = {
  ask: () => ({ name: '', if: [], yes: [], no: [] }),
  set: () => ({ fields: [] }),
  tell: () => ({ who: [], text: '' }),
  email: () => ({ to: { field: '' }, template: 0 }),
  stop: () => ({}),
}
export const newStep = (kind) => ({ id: newId(), do: kind, ...BEGUN[kind]() })

// What a try went through, in the order it is read: [{ id, how }], the start as "start". `how`: 'done', 'left' (nobody to tell),
// 'yes', 'no', or 'failed'. `told`: what the server answered (FlowSteps.h).
export function pathOf(flow, told) {
  const howOf = (id) => {
    const { yes, done } = told.path[id]
    return yes === undefined ? (done ? 'done' : 'left') : yes ? 'yes' : 'no'
  }
  const through = stepsIn(flow.steps).filter(({ step }) => told.path[step.id] || told.trouble?.step === step.id)
  return [{ id: 'start', how: told.starts ? 'done' : 'no' }, ...through.map(({ step }) => ({ id: step.id, how: told.trouble?.step === step.id ? 'failed' : howOf(step.id) }))]
}

// The fields a flow names behind a link, "partner_id.email": what they are called has to be asked of another model.
export function pathsIn(flow) {
  const inText = (text) => [...text.matchAll(/\{\{([\w.]+)\}\}/gu)].map(([, path]) => path)
  const ofStep = (step) => (step.do === 'tell' ? inText(step.text) : step.do === 'set' ? step.fields.map(({ value }) => value.field) : [])
  return stepsIn(flow.steps).flatMap(({ step }) => ofStep(step)).filter((path) => path?.includes('.'))
}
