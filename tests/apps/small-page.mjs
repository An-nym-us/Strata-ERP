// A page as small as the website's own script needs it, for forms and for the pieces of other apps, for a test without a
// browser: elements read from HTML as the server writes it, found by simple selectors, and boxes that are answered and checked
// as a browser checks them.
const PLAIN = ['input', 'br', 'hr', 'img'] // elements without an end
const SAID = ['hidden', 'disabled', 'required', 'checked', 'open'] // attributes that are there or not
const unescaped = (text) => text.replaceAll('&quot;', '"').replaceAll('&#39;', "'").replaceAll('&lt;', '<').replaceAll('&gt;', '>').replaceAll('&amp;', '&')
const fits = (element, simple) => {
  const [, tag, rest] = /^([a-z0-9]*)(.*)$/iu.exec(simple)
  if (rest.endsWith(':disabled')) {
    return !element.isOpen && fits(element, simple.replace(/:disabled$/u, ''))
  }
  return (!tag || element.tag === tag.toLowerCase()) && [...rest.matchAll(/#([\w-]+)|\.([\w-]+)|(:not\()?\[([\w-]+)(?:="?([\w.-]+)"?)?\]\)?/gu)].every(([, id, name, not, key, value]) => (id ? element.id === id : name ? element.classes.has(name) : (value === undefined ? element.has(key) : element.attribute(key) === value) !== Boolean(not)))
}
// One selector with what it stands in before it: ".languages a".
const finds = (element, path) => {
  const [simple, ...around] = path.split(' ').reverse()
  return fits(element, simple) && around.every((outer) => element.parent && element.parent.closest(outer))
}

class Element {
  constructor(tag) {
    const style = {
      setProperty(name, value) {
        this[name] = String(value)
      },
    }
    Object.assign(this, { tag, nodes: [], parent: null, attributes: {}, dataset: {}, style, listeners: {}, classes: new Set(), hidden: false, disabled: false, required: false, checked: false, open: false, typed: undefined })
    Object.assign(this, { scrollIntoView() {}, getBoundingClientRect: () => ({}) }) // nothing is laid out here
    this.classList = { add: (...names) => names.forEach((name) => this.classes.add(name)), remove: (...names) => names.forEach((name) => this.classes.delete(name)) }
  }

  get className() {
    return [...this.classes].join(' ')
  }

  set className(names) {
    this.classes = new Set(names.split(' ').filter(Boolean))
  }

  get children() {
    return this.nodes.filter((node) => node instanceof Element)
  }

  get textContent() {
    return this.nodes.map((node) => (node instanceof Element ? node.textContent : node)).join('')
  }

  set textContent(text) {
    this.nodes = [String(text)]
  }

  get value() {
    if (this.typed !== undefined) {
      return this.typed
    }
    if (this.tag === 'select') {
      return this.querySelectorAll('option')[0].value
    }
    return this.attributes.value ?? (this.tag === 'option' ? this.textContent : '')
  }

  set value(text) {
    this.typed = text
  }

  get name() {
    return this.attributes.name || ''
  }

  get id() {
    return this.attributes.id || ''
  }

  get tagName() {
    return this.tag.toUpperCase()
  }

  get type() {
    return this.typeSet ?? this.attributes.type ?? { button: 'submit', input: 'text', select: 'select-one' }[this.tag] ?? ''
  }

  set type(kind) {
    this.typeSet = kind
  }

  get form() {
    return this.closest('form')
  }

  get lang() {
    return this.attributes.lang || ''
  }

  get href() {
    return new URL(this.attributes.href, 'https://example.com').href
  }

  get elements() {
    return Object.fromEntries(this.querySelectorAll('input').filter((box) => box.attributes.name).map((box) => [box.attributes.name, box]))
  }

  has(key) {
    if (SAID.includes(key)) {
      return this[key]
    }
    return key.startsWith('data-') ? key.slice(5) in this.dataset : key in this.attributes
  }

  attribute(key) {
    if (key.startsWith('data-')) {
      return this.dataset[key.slice(5)]
    }
    return key === 'type' ? (this.typeSet ?? this.attributes.type) : this.attributes[key]
  }

  setAttribute(key, value) {
    if (key.startsWith('data-')) {
      this.dataset[key.slice(5)] = value
    } else if (key === 'class') {
      this.className = value
    } else if (SAID.includes(key)) {
      this[key] = true
    } else {
      this.attributes[key] = value
    }
  }

  removeAttribute(key) {
    if (key.startsWith('data-')) {
      delete this.dataset[key.slice(5)]
    } else if (SAID.includes(key)) {
      this[key] = false
    } else {
      delete this.attributes[key]
    }
  }

  // As the browser makes one: what is typed and ticked goes along, what listens does not.
  cloneNode(deep = false) {
    const made = new Element(this.tag)
    SAID.forEach((key) => (made[key] = this[key]))
    Object.assign(made, { attributes: { ...this.attributes }, dataset: { ...this.dataset }, classes: new Set(this.classes), typed: this.typed, typeSet: this.typeSet })
    made.append(...(deep ? this.nodes.map((node) => (node instanceof Element ? node.cloneNode(true) : node)) : []))
    return made
  }

  all() {
    return this.children.flatMap((one) => [one, ...one.all()])
  }

  querySelectorAll(selector) {
    return this.all().filter((one) => selector.split(', ').some((path) => finds(one, path)))
  }

  querySelector(selector) {
    return this.querySelectorAll(selector)[0] || null
  }

  matches(selector) {
    return selector.split(', ').some((path) => finds(this, path))
  }

  contains(one) {
    return one === this || Boolean(one && one.parent && this.contains(one.parent))
  }

  closest(selector) {
    return this.matches(selector) ? this : this.parent && this.parent.closest(selector)
  }

  put(at, nodes) {
    for (const node of nodes) {
      if (node instanceof Element) {
        node.remove()
        node.parent = this
      }
    }
    this.nodes.splice(at(), 0, ...nodes)
  }

  remove() {
    if (this.parent) {
      this.parent.nodes.splice(this.parent.nodes.indexOf(this), 1)
    }
  }

  append(...nodes) {
    this.put(() => this.nodes.length, nodes)
  }

  prepend(...nodes) {
    this.put(() => 0, nodes)
  }

  before(...nodes) {
    this.parent.put(() => this.parent.nodes.indexOf(this), nodes)
  }

  replaceWith(node) {
    this.before(node)
    this.remove()
  }

  addEventListener(name, work) {
    this.listeners[name] = work
  }

  focus() {
    Element.focused = this
  }

  requestSubmit() {
    this.asksToSend = (this.asksToSend || 0) + 1
  }

  // Whether somebody sees it, and may answer it.
  get isShown() {
    return !this.hidden && (!this.parent || this.parent.isShown)
  }

  // Whether the browser draws it: not in what is hidden, nor in a folded <details>, of which only the summary is seen.
  checkVisibility() {
    const { parent } = this
    const isFolded = Boolean(parent) && parent.tag === 'details' && !parent.open && !(this.tag === 'summary' && parent.children.find((one) => one.tag === 'summary') === this)
    return !this.hidden && !isFolded && (!parent || parent.checkVisibility())
  }

  get isOpen() {
    return !this.disabled && (!this.parent || this.parent.isOpen)
  }
}

export function pageOf(html) {
  const body = new Element('body')
  let at = body
  for (const [, end, tag, attributes, text] of html.matchAll(/<(\/?)([a-z0-9]+)([^>]*)>|([^<]+)/gu)) {
    if (text !== undefined) {
      at.append(unescaped(text))
    } else if (end) {
      at = at.parent
    } else {
      const element = new Element(tag)
      for (const [, key, value] of attributes.matchAll(/([\w-]+)(?:="([^"]*)")?/gu)) {
        element.setAttribute(key, unescaped(value || ''))
      }
      at.append(element)
      at = PLAIN.includes(tag) ? at : element
    }
  }
  return body
}
export const focused = () => Element.focused

// Answers a box as a person does, and tells the form.
export function answer(form, box, said) {
  if (!box.isShown || !box.isOpen) {
    throw new Error('nobody can answer this one')
  }
  if (typeof said === 'boolean') {
    box.checked = said
  } else {
    box.value = said
  }
  form.listeners.input()
}
// Presses the button that sends: false where the browser asks for an answer first. A box that must be answered and is not
// seen would hold a visitor up without a word.
export async function press(form) {
  const open = form.querySelectorAll('input, select, textarea').filter((box) => box.required && box.isOpen && !(box.attribute('type') === 'checkbox' ? box.checked : box.value))
  if (open.some((box) => !box.isShown)) {
    throw new Error('a box that is not seen is asked for')
  }
  if (open.length) {
    return false
  }
  await form.listeners.submit({ preventDefault() {} })
  return true
}
