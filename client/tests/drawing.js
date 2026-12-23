// What the client's unit tests draw a component with, in place of a browser: plain objects that keep which node is in which
// and in what order, as Vue's patching walks them; a component's own template made into its render function; and what Vue
// said while drawing, so that a test can require it to be nothing (a name the template uses that the component does not
// give, an error while drawing).
import { readFileSync } from 'node:fs'
import { compile, createRenderer } from 'vue'

// What a leaving transition reads to make the browser lay the page out again.
const ownerDocument = { body: { offsetHeight: 0 } }
const nodeOf = (fields) => ({ parent: null, children: [], classList: { add() {}, remove() {} }, style: {}, ownerDocument, ...fields })

function takeOut(node) {
  const { parent } = node
  if (parent) {
    parent.children.splice(parent.children.indexOf(node), 1)
    node.parent = null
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
  patchProp() {},
}

export const { createApp } = createRenderer(nodeOps)

// The render function of a single-file component's <template>, as the build makes it.
export function templateOf(componentFile) {
  return compile(/<template>([\s\S]*)<\/template>/.exec(readFileSync(componentFile, 'utf8'))[1])
}

// Gives a function that lists what went wrong while `app` drew, leaving out the components a unit test does not register.
export function watchDrawing(app) {
  const said = []
  app.config.warnHandler = (message) => said.push(message)
  return () => said.filter((one) => !one.startsWith('Failed to resolve component'))
}
