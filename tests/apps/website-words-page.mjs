// A page as small as words with looks need it, for tests without a browser: elements with letters in them, read from HTML, a box in which
// words are typed with its listeners, and which of its letters are chosen.
import { drawn, editorFile, vue } from './website-world.mjs'
import { moduleOf } from '@client-tests/component.js'

const TEXT = 3
const COMMENT = 8
const ALONE = ['BR', 'IMG', 'INPUT', 'META', 'HR'] // elements without an end
const camel = (name) => name.replace(/-([a-z])/gu, (_whole, letter) => letter.toUpperCase())

class PageNode {
  constructor(nodeName, nodeType = 1, data = '') {
    Object.assign(this, { nodeName, nodeType, data, childNodes: [], parentNode: null, attributes: {}, heard: {}, classes: new Set() })
    this.style = { setProperty: (name, value) => (this.style[name] = value) }
    this.classList = { add: (name) => this.classes.add(name), remove: (name) => this.classes.delete(name) }
  }

  get textContent() {
    return this.nodeType === TEXT ? this.data : this.childNodes.map((node) => node.textContent).join('')
  }

  get nextElementSibling() {
    const all = this.parentNode.childNodes
    return all.slice(all.indexOf(this) + 1).find(({ nodeType }) => nodeType === 1) || null
  }

  get previousElementSibling() {
    const all = this.parentNode.childNodes
    return all.slice(0, all.indexOf(this)).findLast(({ nodeType }) => nodeType === 1) || null
  }

  get outerHTML() {
    if (this.nodeType === TEXT) {
      return this.data.replaceAll('&', '&amp;').replaceAll('<', '&lt;')
    }
    const name = this.nodeName.toLowerCase()
    const said = Object.entries(this.attributes).map(([key, value]) => ` ${key}="${value}"`).join('')
    return `<${name}${said}>${ALONE.includes(this.nodeName) ? '' : `${this.childNodes.map((node) => node.outerHTML).join('')}</${name}>`}`
  }

  append(...nodes) {
    nodes.forEach((node) => (node.parentNode = this))
    this.childNodes.push(...nodes)
  }

  replaceChildren(...nodes) {
    this.childNodes = []
    this.append(...nodes)
  }

  setAttribute(name, value) {
    this.attributes[name] = value
    if (name === 'style') {
      value.split(';').map((one) => one.split(':')).filter((one) => one.length === 2).forEach(([key, said]) => (this.style[camel(key.trim())] = said.trim()))
    }
  }

  getAttribute(name) {
    return this.attributes[name] ?? null
  }

  contains(node) {
    return node === this || Boolean(node?.parentNode && this.contains(node.parentNode))
  }

  focus() {
    this.isFocused = true
  }

  addEventListener(name, work, { capture, signal }) {
    this.heard[name] = work
    this.isFirst = capture // before the one who made the box hears of it
    signal.addEventListener('abort', () => delete this.heard[name])
  }

  // Tells it of something that happens, and gives whether it kept the browser from doing it.
  hear(name, event = {}) {
    let isKept = false
    this.heard[name]?.({ timeStamp: 0, shiftKey: false, ctrlKey: false, preventDefault: () => (isKept = true), stopImmediatePropagation() {}, ...event })
    return isKept
  }
}
export const textNode = (data) => new PageNode('#text', TEXT, data)
export const elementOf = (tag, ...inside) => {
  const element = new PageNode(tag.toUpperCase())
  element.append(...inside)
  return element
}

const unescaped = (text) => text.replaceAll('&nbsp;', '\u00a0').replaceAll('&quot;', '"').replaceAll('&lt;', '<').replaceAll('&gt;', '>').replaceAll('&amp;', '&')
// The body of a page with this HTML, as far as tests write it.
export function bodyOf(html) {
  const body = elementOf('body')
  let at = body
  for (const [, comment, raw, inRaw, end, tag, attributes, text] of html.matchAll(/<!--([\s\S]*?)-->|<(script|style)[^>]*>([\s\S]*?)<\/\2>|<(\/?)([a-z][\w:]*)((?:"[^"]*"|[^>"])*)>|([^<]+)/giu)) {
    if (comment !== undefined) {
      at.append(new PageNode('#comment', COMMENT, comment))
    } else if (raw) {
      at.append(elementOf(raw, textNode(inRaw)))
    } else if (text !== undefined) {
      at.append(textNode(unescaped(text)))
    } else if (end) {
      at = at.parentNode
    } else {
      const element = elementOf(tag)
      for (const [, name, value = ''] of attributes.matchAll(/([\w-]+)(?:="([^"]*)")?/gu)) {
        element.setAttribute(name, unescaped(value))
      }
      at.append(element)
      at = ALONE.includes(element.nodeName) ? at : element
    }
  }
  return body
}

// Gives the page and what a browser has beside it to all code, until `leave`. `selection.range` is what is chosen.
export function beginPage() {
  const before = ['document', 'getSelection', 'addEventListener', 'DOMParser'].map((name) => [name, globalThis[name]])
  const page = { parsed: [], listeners: {} }
  const selection = {
    range: null,
    get rangeCount() {
      return this.range ? 1 : 0
    },
    get anchorNode() {
      return this.range?.startContainer ?? null
    },
    getRangeAt() {
      return this.range
    },
    setBaseAndExtent(startContainer, startOffset, endContainer, endOffset) {
      this.range = { startContainer, startOffset, endContainer, endOffset, commonAncestorContainer: startContainer }
    },
  }
  Object.assign(globalThis, {
    document: { activeElement: null, createElement: elementOf, createTextNode: textNode },
    getSelection: () => selection,
    addEventListener: (name, work) => (page.listeners[name] = work),
    DOMParser: function DOMParser() {
      return {
        parseFromString: (html, kind) => {
          page.parsed.push(kind)
          return { body: bodyOf(html) }
        },
      }
    },
  })
  return Object.assign(page, { selection, leave: () => Object.assign(globalThis, Object.fromEntries(before)) })
}
// What the clipboard holds, or takes.
export const clipboard = (held = {}) => ({ held, getData: (kind) => held[kind] || '', setData: (kind, text) => (held[kind] = text) })

// The bar over a box with these words, drawn as it is (WordTools.vue), but nothing is measured. `more`: what else is said of the typing;
// `heard`: what the bar tells; `choose(from, to)`: letters.
export async function barWith(runs, more = {}) {
  const { placeAt, readAll, readRuns, show } = await import(editorFile('runs.js'))
  const { reactive } = await import(vue)
  const box = elementOf('div')
  show(runs, box)
  const heard = []
  const typing = reactive({ owner: { item: 'a' }, path: 'text', kind: 'runs', isPlain: false, box: { top: 200 }, acts: null, element: { nodeName: 'P' }, ...more })
  const unmeasured = moduleOf(`export * from '${vue}'\nexport const onMounted = () => {}`)
  const one = await drawn('WordTools.vue', { box, typing, onChanged: () => heard.push(readRuns(box)), onDone: () => heard.push('done') }, { vue: unmeasured })
  const choose = (from, to = from) => globalThis.getSelection().setBaseAndExtent(...placeAt(box, from), ...placeAt(box, to))
  return Object.assign(one, { box, heard, typing, choose, now: () => readAll(box) })
}
