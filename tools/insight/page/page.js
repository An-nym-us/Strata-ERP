// The Insight window: follows what the hub tells, shows the steps of a press in their order, and the code of the step it stands at.
const { devicePixelRatio, document, EventSource, getComputedStyle } = globalThis
const SPEEDS = [1200, 600, 250, 100, 40] // milliseconds a step is shown while it walks by itself
const ROW = 20 // pixels a step is high (page.css, #steps li)
const BEYOND = 10 // steps drawn above and below those in sight
const AGAIN = 400 // the least between two drawings of a press that is still going on
const STRIP_ROWS = 7
const STRIP_ROW = 10
const SETTLED = 400 // after the last news of a press it is taken for done, and walked through

const at = (id) => document.getElementById(id)
const state = { list: [], shown: null, guess: null, steps: [], functions: {}, place: 0, playing: null, waits: null, drawn: 0, wanted: '', busy: false }
const files = new Map()

const made = (tag, className, ...inside) => {
  const element = document.createElement(tag)
  element.className = className
  element.append(...inside)
  return element
}
const length = (micros) => (micros === null || micros === undefined ? '' : micros >= 1000 ? `${(micros / 1000).toFixed(micros >= 100000 ? 0 : 1)} ms` : `${Math.round(micros)} µs`)
const ask = async (path) => {
  const answer = await fetch(path)
  return answer.ok ? answer.json() : null
}
const functionOf = (step) => (step && step.call !== undefined ? state.functions[step.call] : null)
const layerOf = (step) => (step.ask ? 'ask' : functionOf(step)?.layer || 'engine')
const layers = () => [...document.querySelectorAll('.layers input:checked')].map((one) => one.value).join()

// Whether something is worth a line by itself: what ran without a press, or did next to nothing (a listener that looked and went), is not.
const isSmall = (one) => one.kind === 'background' || (one.kind !== 'click' && one.questions === 0 && one.client <= 3)

function drawActions() {
  const shown = state.list.filter((one) => !isSmall(one) || at('background').checked)
  at('actions').replaceChildren(...shown.toReversed().map((one) => {
    const about = `${one.kind} · ${length(one.took)} · ${one.client} client${one.questions ? `, ${one.server} server` : ''}`
    const line = made('li', '', made('b', '', one.label || one.kind), made('small', '', about))
    line.setAttribute('aria-current', String(!state.guess && one.id === state.shown))
    line.dataset.id = one.id
    return line
  }))
}

// Which function it is, where, and who called it.
function drawWhere(step, one) {
  if (!one) {
    at('where').replaceChildren(step?.ask ? `The client asks the server: ${step.ask}${step.status ? ` (${step.status})` : ''}` : step?.note || '')
    return
  }
  const above = functionOf(state.steps[step.parent - 1])
  const from = above && step.calledAt ? `, called by ${above.name} in line ${step.calledAt}${above.file === one.file ? '' : ` of ${above.file}`}` : ''
  at('where').replaceChildren(made('b', '', one.name), ` ${one.file}:${one.line}${from}`, ...(one.odoo ? [` · method "${one.odoo}"`] : []), ...(one.said ? [made('p', '', one.said)] : []))
}
// The function in its file, and in it the lines that call the steps after it.
function light(step, one) {
  const lines = [...at('code').children]
  for (const lit of at('code').querySelectorAll('.inside, .calls')) {
    lit.className = ''
  }
  lines.slice(one.line - 1, one.end).forEach((line, number) => {
    line.className = number === 0 ? 'inside first' : 'inside'
  })
  state.steps.filter((other) => other.parent === step.step && other.calledAt).forEach((child) => lines[child.calledAt - 1]?.classList.add('calls'))
  lines[one.line - 1]?.scrollIntoView({ block: one.end - one.line > 25 ? 'start' : 'center' })
}
async function drawCode() {
  const step = state.steps[state.place]
  const one = functionOf(step)
  state.drawn += 1
  const mine = state.drawn
  drawWhere(step, one)
  if (!one) {
    at('code').replaceChildren()
    delete at('code').dataset.file
    return
  }
  if (!files.has(one.file)) {
    files.set(one.file, ask(`/code?file=${encodeURIComponent(one.file)}`))
  }
  const file = await files.get(one.file)
  if (mine !== state.drawn || !file) {
    return
  }
  if (at('code').dataset.file !== one.file) {
    at('code').dataset.file = one.file
    at('code').replaceChildren(...file.text.split('\n').map((line, number) => made('div', '', made('span', '', String(number + 1)), line || ' ')))
  }
  light(step, one)
}

const nameOf = (step) => functionOf(step)?.name || step.ask || step.note || `function ${step.call}`
const isWanted = (step) => state.wanted === '' || `${nameOf(step)} ${functionOf(step)?.file || ''}`.toLowerCase().includes(state.wanted)

// The steps in sight, and no others: there may be thousands.
function drawRows() {
  const list = at('steps')
  const first = Math.max(0, Math.floor(list.scrollTop / ROW) - BEYOND)
  const some = state.steps.slice(first, first + Math.ceil(list.clientHeight / ROW) + (2 * BEYOND))
  at('rows').style.height = `${state.steps.length * ROW}px`
  at('rows').replaceChildren(...some.map((step, number) => {
    const one = functionOf(step)
    const name = made('span', 'name', nameOf(step))
    name.style.marginLeft = `${step.depth * 12}px`
    const line = made('li', `${layerOf(step)}${step.maybe ? ' maybe' : ''}${isWanted(step) ? '' : ' unlike'}`, made('span', 'number', String(step.step)), name, ...(step.times > 1 ? [made('span', 'times', `×${step.times}`)] : []), made('span', 'file', step.maybe ? 'only if · ' : '', one ? `${one.file.split('/').at(-1)}:${one.line}` : ''), made('span', 'took', length(step.took)))
    line.style.top = `${(first + number) * ROW}px`
    line.dataset.place = first + number
    line.setAttribute('aria-current', String(first + number === state.place))
    return line
  }))
}

// Every step over the time it took, each below the one that called it.
const spans = () => {
  const timed = state.steps.filter((one) => one.time !== undefined)
  const begun = timed.reduce((least, one) => Math.min(least, one.time), Infinity)
  const end = timed.reduce((most, one) => Math.max(most, one.time + (one.took || 0)), 0)
  return { begun, whole: Math.max(1, end - begun), isTimed: timed.length > 0 }
}
function drawStrip() {
  const strip = at('strip')
  const { begun, whole, isTimed } = spans()
  strip.hidden = !isTimed
  strip.width = strip.clientWidth * devicePixelRatio
  strip.height = strip.clientHeight * devicePixelRatio
  const brush = strip.getContext('2d')
  brush.scale(devicePixelRatio, devicePixelRatio)
  const colours = getComputedStyle(document.documentElement)
  const draw = (one, colour) => {
    brush.fillStyle = colour
    brush.fillRect((strip.clientWidth * (one.time - begun)) / whole, 3 + (Math.min(one.depth, STRIP_ROWS - 1) * STRIP_ROW), Math.max(1, (strip.clientWidth * (one.took || 0)) / whole), STRIP_ROW - 1)
  }
  if (isTimed) {
    state.steps.forEach((one) => draw(one, colours.getPropertyValue(`--${layerOf(one)}`)))
    draw(state.steps[state.place], colours.getPropertyValue('--ink'))
  }
}
// The step that stands at a place of the strip, the deepest there; -1 for none.
function placeAt({ offsetX, offsetY }) {
  const { begun, whole } = spans()
  const time = begun + ((whole * offsetX) / at('strip').clientWidth)
  const depth = Math.floor((offsetY - 3) / STRIP_ROW)
  return state.steps.findLastIndex((one) => Math.min(one.depth, STRIP_ROWS - 1) === depth && one.time <= time && one.time + (one.took || 0) + (whole / 200) >= time)
}

function go(place) {
  if (!state.steps.length) {
    return
  }
  state.place = Math.max(0, Math.min(place, state.steps.length - 1))
  const list = at('steps')
  const top = state.place * ROW
  if (top < list.scrollTop || top + (3 * ROW) > list.scrollTop + list.clientHeight) {
    list.scrollTop = top - (list.clientHeight / 3)
  }
  at('place').textContent = `${state.place + 1} of ${state.steps.length}`
  drawRows()
  drawStrip()
  drawCode()
}

function pause() {
  clearTimeout(state.playing)
  state.playing = null
  at('play').textContent = 'Play'
}
function play() {
  at('play').textContent = 'Pause'
  state.playing = setTimeout(() => {
    if (state.place >= state.steps.length - 1) {
      pause()
      return
    }
    go(state.place + 1)
    play()
  }, SPEEDS[at('speed').value])
}

function drawSteps(title, place = 0) {
  at('title').replaceChildren(...title)
  at('empty').hidden = state.steps.length > 0
  drawRows()
  drawStrip()
  go(place)
}

// Shows a press. `again`: it is shown already and has more steps now.
async function show(id, again = false) {
  const told = await ask(`/action?id=${encodeURIComponent(id)}&layers=${layers()}`)
  if (!told) {
    return
  }
  const place = again && state.shown === id && !state.guess ? state.place : 0
  if (!again) {
    pause()
  }
  Object.assign(state, { shown: id, guess: null, steps: told.steps, functions: told.functions })
  const { label, kind, took, client, server, questions } = told.summary
  drawSteps([made('b', '', label || kind), made('small', '', ` ${kind} · ${length(took)} · ${client} functions in the client, ${server} in the server, ${questions} questions to it${told.isCut ? ' · only the first steps are shown' : ''}`)], place)
  drawActions()
}

// What is shown went on meanwhile: drawn again, but not at every piece of news.
function showAgain() {
  if (state.busy) {
    return
  }
  state.busy = true
  const done = () => {
    state.busy = false
  }
  setTimeout(() => (state.shown && !state.guess ? show(state.shown, true).then(done, done) : done()), AGAIN)
}

function showGuess(told) {
  pause()
  if (told.last) {
    show(told.last)
    return
  }
  Object.assign(state, { guess: told, steps: told.steps, functions: told.functions })
  const handlers = told.handlers.map((one) => `@${one.event}="${one.expression}"`).join(' ')
  drawSteps([made('span', 'guess', 'if you press it'), made('b', '', told.label), made('small', '', ` ${told.file}:${told.line} ${handlers}`)])
  drawActions()
}

function news({ list, changed }) {
  state.list = list
  drawActions()
  const presses = list.filter((one) => !isSmall(one))
  const newest = presses.at(-1)
  if (at('follow').checked && newest && changed.includes(newest.id) && newest.id !== state.shown) {
    files.clear() // the code may have been changed since
    delete at('code').dataset.file
    show(newest.id)
  } else if (changed.includes(state.shown) && !state.guess) {
    showAgain()
  }
  if (at('follow').checked && newest && changed.includes(newest.id)) {
    clearTimeout(state.waits)
    state.waits = setTimeout(() => state.shown === newest.id && state.place === 0 && !state.guess && !state.playing && play(), SETTLED)
  }
  if (!list.length) {
    Object.assign(state, { shown: null, guess: null, steps: [], functions: {} })
    at('title').textContent = 'Press or point at something in the traced Strata.'
    at('empty').hidden = false
    drawRows()
    drawStrip()
  }
}

const source = new EventSource('/events')
source.addEventListener('message', ({ data }) => {
  const told = JSON.parse(data)
  if (told.what === 'actions') {
    news(told)
  } else if (at('hovers').checked && !state.playing && told.steps.length) {
    showGuess(told)
  }
})
source.addEventListener('open', () => {
  at('link').textContent = ''
})
source.addEventListener('error', () => {
  at('link').textContent = 'Insight is not running'
})

const toggle = () => (state.playing ? pause() : play())
at('play').addEventListener('click', toggle)
at('back').addEventListener('click', () => {
  pause()
  go(state.place - 1)
})
at('next').addEventListener('click', () => {
  pause()
  go(state.place + 1)
})
at('actions').addEventListener('click', ({ target }) => target.closest('[data-id]') && show(target.closest('[data-id]').dataset.id))
at('clear').addEventListener('click', () => fetch('/clear', { method: 'POST' }))
at('background').addEventListener('change', drawActions)
at('search').addEventListener('input', () => {
  state.wanted = at('search').value.trim().toLowerCase()
  drawRows()
})
at('search').addEventListener('keydown', ({ key }) => { // the next one that is like it, from the first again after the last
  if (key === 'Enter') {
    const next = state.steps.findIndex((step, number) => number > state.place && isWanted(step))
    go(next < 0 ? Math.max(0, state.steps.findIndex((step) => isWanted(step))) : next)
  }
})
at('steps').addEventListener('scroll', drawRows)
at('steps').addEventListener('click', ({ target }) => {
  const line = target.closest('[data-place]')
  if (line) {
    pause()
    go(Number(line.dataset.place))
  }
})
at('strip').addEventListener('click', (event) => {
  const place = placeAt(event)
  if (place >= 0) {
    pause()
    go(place)
  }
})
globalThis.addEventListener('resize', () => {
  drawRows()
  drawStrip()
})
document.querySelector('.layers').addEventListener('change', () => state.shown && !state.guess && show(state.shown))
document.addEventListener('keydown', (event) => {
  const step = { ArrowDown: 1, ArrowUp: -1 }[event.key]
  if (event.target.matches('input, button') || (!step && event.key !== ' ')) {
    return
  }
  event.preventDefault()
  if (step) {
    pause()
    go(state.place + step)
  } else {
    toggle()
  }
})
