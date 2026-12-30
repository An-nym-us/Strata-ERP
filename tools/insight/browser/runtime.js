// In the page of the traced client, before anything else of it: keeps which function was called by which, back to the press, the
// key or the start of the page all of it came from, and sends that to the Insight hub. Each function in the client calls enter()
// and leave() (instrument-client.mjs). What functions are given and what is typed is never sent, only names of things.
(() => {
  const { document, Element, Headers, location } = globalThis
  const SENT_EVERY = 40 // milliseconds
  const FOLLOWED = 10000 // what a press leads to later than this is no part of it any more: screens ask again without end
  const SOON = 1000 // a timer set for later than this is not followed
  const MOST = 20000 // functions of one press
  const LABEL = 60
  const RESTS = 300 // how long the pointer is on something before it counts
  const MOVED = 12 // pixels the pointer goes from where it pressed before it points at something again
  const EVENTS = ['click', 'dblclick', 'change', 'input', 'submit', 'keydown', 'mousedown', 'pointerdown', 'drop', 'contextmenu', 'popstate', 'hashchange']
  const page = Math.random().toString(36).slice(2, 8)
  const ask = globalThis.fetch.bind(globalThis)
  const later = globalThis.setTimeout.bind(globalThis)
  let made = 0
  let now = null // the function at work, or what began it all; null while nothing of the client runs
  let waiting = []
  let isAsked = false

  const nextId = () => {
    made += 1
    return `${page}-${made}`
  }
  const time = () => Math.round((performance.timeOrigin + performance.now()) * 1000) // microseconds, as the server's

  function send() {
    isAsked = false
    const events = waiting
    waiting = []
    ask('/@insight/events', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(events), keepalive: events.length < 200 }).catch(() => null)
  }
  function tell(event) {
    waiting.push(event)
    if (!isAsked) {
      isAsked = true
      later(send, SENT_EVERY)
    }
  }

  // What everything of one press hangs on. It is told of when the first function runs: most events reach none.
  const beginning = (kind, label, where) => ({ id: nextId(), kind, label, where, begun: performance.now(), isTold: false, count: 0 })
  function told(root) {
    if (!root.isTold) {
      root.isTold = true
      tell({ what: 'root', id: root.id, kind: root.kind, label: root.label, where: root.where, time: time() })
    }
    return root
  }
  const isOver = (root) => performance.now() - root.begun > FOLLOWED

  const begin = (one) => {
    now = one
  }
  const end = (one) => {
    now = now === one ? null : now
  }

  class Call {
    constructor(id, under) {
      this.root = under.root || under
      this.id = id
      this.before = now
    }

    // The same again after waiting: what runs from here on is its work.
    back(value) {
      this.before = now === this ? this.before : now
      begin(this)
      return value
    }

    // It is about to wait, and whoever called it goes on.
    wait(value) {
      if (now === this) {
        now = this.before
      }
      return value
    }

    leave() {
      if (now === this) {
        now = this.before
      }
      if (this.id) {
        tell({ what: 'leave', id: this.id, time: time() })
      }
    }
  }

  function enter(number) {
    const under = now && !isOver(now.root || now) ? now : beginning('background', 'By itself', null)
    const root = told(under.root || under)
    root.count += 1
    const isLeftOut = root.count > MOST
    const call = new Call(isLeftOut ? '' : nextId(), under)
    if (!isLeftOut) {
      tell({ what: 'enter', id: call.id, root: root.id, under: under.id, call: number, time: time() })
    }
    now = call
    return call
  }

  // `work` as a part of what is at work now, whenever it runs.
  function kept(work) {
    const mine = now
    if (typeof work !== 'function' || !mine) {
      return work
    }
    return (...given) => { // timers, frames and promises give no `this` to what they call
      const before = now
      now = isOver(mine.root || mine) ? null : mine
      try {
        return work(...given)
      } finally {
        now = before
      }
    }
  }
  const { then } = Promise.prototype
  Reflect.defineProperty(Promise.prototype, 'then', { configurable: true, writable: true, value(done, failed) {
    return Reflect.apply(then, this, [kept(done), kept(failed)])
  } })
  globalThis.setTimeout = (work, ms = 0, ...given) => later(ms <= SOON ? kept(work) : work, ms, ...given)
  for (const name of ['requestAnimationFrame', 'queueMicrotask']) {
    const own = globalThis[name].bind(globalThis)
    globalThis[name] = (work) => own(kept(work))
  }

  // A question to the server carries the number of this place, so that what the server does stands under it.
  globalThis.fetch = async (address, options = {}) => {
    const path = typeof address === 'string' ? address : ''
    const under = now
    if (!path.startsWith('/api') || !under || under.id === '') {
      return ask(address, options)
    }
    const id = nextId()
    const headers = new Headers(options.headers)
    headers.set('X-Strata-Insight', id)
    tell({ what: 'ask', id, root: told(under.root || under).id, under: under.id, method: options.method || 'GET', path, time: time() })
    let status = 0
    try {
      const answer = await ask(address, { ...options, headers })
      ;({ status } = answer)
      return answer
    } finally {
      tell({ what: 'answered', id, status, time: time() })
    }
  }

  const PRESSED = 'button, a, [role="button"], [role="menuitem"], [role="option"], [role="tab"], summary, label, select, input, textarea, [data-insight]'
  // What a thing on the screen is called. Never what is typed in it.
  function labelOf(element) {
    const isTyped = element.matches('input, textarea, select, [contenteditable]')
    const words = element.getAttribute('aria-label') || (isTyped ? element.name || element.placeholder || element.id : element.innerText.trim()) || element.title || element.tagName.toLowerCase()
    return words.replace(/\s+/gu, ' ').trim().slice(0, LABEL)
  }
  const listening = (target) => (target instanceof Element ? target.closest('[data-insight]') : null)

  // The model and method a button of a view calls: the client draws them all with one component, so the code alone cannot say it.
  function buttonOf(element) {
    const found = {}
    for (let part = element.__vueParentComponent; part && !found.model; part = part.parent) {
      const { node, model } = part.props
      if (!found.method && node?.tag === 'button' && node.attrs?.type === 'object') {
        found.method = node.attrs.name
      }
      if (typeof model === 'string') {
        found.model = model
      }
    }
    return found.method ? found : null
  }
  // The files of the components a thing stands in, the nearest first: which of two functions of one name is meant there.
  function filesRound(element) {
    const files = new Set()
    for (let part = element.__vueParentComponent; part; part = part.parent) {
      files.add(part.type.__file)
    }
    return [...files].filter(Boolean).map((file) => file.replace(/^.*\/(?=client\/src\/)/u, ''))
  }
  function whereOf(element) {
    return element ? { element: Number(element.dataset.insight), files: filesRound(element), ...buttonOf(element) } : null
  }

  function labelOfEvent(event) {
    const by = event.submitter || event.target // a form is called by the button that sent it
    const element = by instanceof Element ? by.closest(PRESSED) || by : null
    const key = event.type === 'keydown' ? ` ${event.key.length > 1 ? event.key : 'a letter'}` : ''
    return `${element ? labelOf(element) : 'the page'}${key}`
  }
  for (const name of EVENTS) {
    globalThis.addEventListener(name, (event) => {
      const root = beginning(name, labelOfEvent(event), whereOf(listening(event.target)))
      begin(root)
      later(() => end(root)) // after everything that listens
    }, true)
  }

  // What the pointer rests on. It only passes over most things, on its way to the other window too; and after a press what was
  // pressed often makes room for something else under it, which nobody pointed at.
  let hovered = null
  let resting = 0
  let pressed = null // where, until the pointer moves away from there
  globalThis.addEventListener('pointerdown', ({ clientX, clientY }) => {
    pressed = { clientX, clientY }
    clearTimeout(resting)
  }, true)
  globalThis.addEventListener('pointermove', ({ target, clientX, clientY }) => {
    if (pressed && Math.hypot(clientX - pressed.clientX, clientY - pressed.clientY) < MOVED) {
      return
    }
    pressed = null
    const element = listening(target)
    if (element === hovered) {
      return
    }
    hovered = element
    clearTimeout(resting)
    if (element) {
      resting = later(() => element.isConnected && tell({ what: 'hover', label: labelOf(element.closest(PRESSED) || element), where: whereOf(element) }), RESTS)
    }
  }, true)

  const start = beginning('start', `Opening ${location.pathname}`, null)
  begin(start)
  document.addEventListener('DOMContentLoaded', () => end(start))
  globalThis.strataInsight = { enter }
})()
