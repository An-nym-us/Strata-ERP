// What the client's unit tests draw a component with, in place of a browser: plain objects that keep which node is in which
// and in what order, as Vue's patching walks them; a component's own template made into its render function; and what Vue
// said while drawing, so that a test can require it to be nothing (a name the template uses that the component does not
// give, an error while drawing).
import { readFileSync } from 'node:fs'
import { compile, createRenderer, toRaw } from 'vue'

import './client-loader.mjs' // a part imports the parts it draws

// The page every drawn node is on: which of them has the keyboard's focus, and what a leaving transition reads to make the
// browser lay the page out again.
const ownerDocument = { activeElement: null, body: { offsetHeight: 0 } }
const allIn = (node) => (node.children || []).flatMap((child) => [child, ...allIn(child)])
export const nodeOf = (fields) => ({
  parent: null,
  children: [],
  getRootNode() {
    return this.parent ? this.parent.getRootNode() : this
  },
  classList: { add() {}, remove() {} },
  focus(how) {
    ownerDocument.activeElement = toRaw(this) // a plain object in a ref is wrapped by Vue, as no node of a browser is
    ownerDocument.hasScrolled = !how?.preventScroll // a browser scrolls to what gets the focus, unless told not to
  },
  addEventListener() {},
  querySelector: () => null,
  querySelectorAll(tags) {
    return allIn(this).filter((node) => tags.split(', ').includes(node.tag))
  },
  matches: () => false,
  scrollWidth: 0,
  clientWidth: 0,
  style: {},
  ownerDocument,
  ...fields,
})

function takeOut(node) {
  const { parent } = node
  if (parent) {
    parent.children.splice(parent.children.indexOf(node), 1)
    node.parent = null
    if ([node, ...allIn(node)].includes(ownerDocument.activeElement)) {
      ownerDocument.activeElement = ownerDocument.body // what leaves the page loses the focus
    }
  }
}

const nodeOps = {
  insert(node, parent, anchor = null) {
    takeOut(node)
    parent.children ??= [] // the place a test mounts in is a plain {}
    const at = anchor ? parent.children.indexOf(anchor) : -1
    parent.children.splice(at < 0 ? parent.children.length : at, 0, node)
    node.parent = parent
  },
  remove: takeOut,
  createElement: (tag) => nodeOf({ tag }),
  createText: (text) => nodeOf({ text }),
  createComment: (text) => nodeOf({ comment: text }),
  setText(node, text) {
    node.text = text
  },
  setElementText(node, text) {
    node.children.forEach((child) => (child.parent = null))
    node.children = []
    node.text = text
  },
  parentNode: (node) => node?.parent ?? null, // an update queued before the test unmounted may come after it
  nextSibling: (node) => (node.parent ? (node.parent.children[node.parent.children.indexOf(node) + 1] ?? null) : null),
  querySelector: () => null,
  setScopeId() {},
  cloneNode: (node) => nodeOf({ tag: node.tag }),
  insertStaticContent(content, parent, anchor) {
    const node = nodeOf({ html: content })
    nodeOps.insert(node, parent, anchor)
    return [node, node]
  },
  patchProp(node, name, _before, value) {
    node.given = { ...node.given, [name]: value }
    if (name === 'value') {
      node.value = String(value ?? '') // a page keeps it as text
    }
  },
}

export const { createApp } = createRenderer(nodeOps)

// The render function of a single-file component's <template>, as the build makes it.
export function templateOf(componentFile) {
  return compile(/<template>([\s\S]*)<\/template>/u.exec(readFileSync(componentFile, 'utf8'))[1])
}

// Gives a function that lists what went wrong while `app` drew, leaving out the components a unit test does not register.
export function watchDrawing(app) {
  const said = []
  app.config.warnHandler = (message) => said.push(message)
  return () => said.filter((one) => !one.startsWith('Failed to resolve component'))
}

// A single-file component as the browser gets it, its script with its imports (`stubs`: some of them by another module) and
// its template. `file` is seen from the tests' folder. Of what it draws inside itself it gets only what the test registers by
// name (app.component), its own or one of pretence.
export async function partOf(file, stubs = {}) {
  const place = new URL(file, import.meta.url)
  const [, script] = /<script\b[^>]*>([\s\S]*?)<\/script\b[^>]*>/iu.exec(readFileSync(place, 'utf8'))
  const code = script.replace(/from '([^']+)'/gu, (whole, spec) => `from '${stubs[spec] || (spec.startsWith('.') ? new URL(spec, place).href : import.meta.resolve(spec))}'`)
  return { ...(await import(`data:text/javascript;base64,${Buffer.from(code).toString('base64')}`)).default, components: {}, render: templateOf(place) }
}

// Everything a drawn node says, in the order it is read.
export const textOf = (node) => (node.text || '') + (node.children || []).map(textOf).join(' ')

// What a component's setup() gives, on a page of its own; `around` is what the parts above it provide.
export function opened(component, props = {}, around = {}, emit = () => {}) {
  let got = null
  const app = createApp({
    name: 'PageOfItsOwn',

    setup: () => {
      got = component.setup(props, { emit, expose() {} })
      return () => null
    },
  })
  Reflect.ownKeys(around).forEach((name) => app.provide(name, around[name]))
  app.mount({})
  return { got, close: () => app.unmount() }
}
