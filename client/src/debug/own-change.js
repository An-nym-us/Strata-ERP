// A change to a screen as an app would write it, made for an element that was pointed at, and where in the text it goes.
// No screen, no server.
import { xpathOf } from './view-tree.js'

const GAP = '    '
const CARET = '\0' // where typing goes on, in the texts below: taken out before they are used

// What can be done to an element: `key` as the editor names it, `label` in the client's words.
export const CHANGES = [
  { key: 'after', label: 'Add after it' },
  { key: 'before', label: 'Add before it' },
  { key: 'inside', label: 'Add inside it' },
  { key: 'attributes', label: 'Change an attribute' },
  { key: 'hide', label: 'Hide it' },
  { key: 'replace', label: 'Put something in its place' },
]

const escaped = (text) => text.replace(/&/gu, '&amp;').replace(/</gu, '&lt;').replace(/"/gu, '&quot;')

// The element as a change names it: by its tag and name where no other has them, by the way to it otherwise.
function namedBy(root, path) {
  const way = xpathOf(root, path)
  const plain = /^\/\/([\w.-]+)\[@name='([^']*)'\]$/u.exec(way)
  return plain ? { tag: plain[1], says: `name="${escaped(plain[2])}"` } : { tag: 'xpath', says: `expr="${escaped(way)}"` }
}

function insideOf(how) {
  if (how === 'hide') {
    return `<attribute name="invisible">1</attribute>${CARET}`
  }
  return how === 'attributes' ? `<attribute name="${CARET}"></attribute>` : `<field name="${CARET}"/>`
}

// The text with one change more, at its end, and the place where typing goes on: { text, caret }.
export function withChange(text, root, path, how) {
  const { tag, says } = namedBy(root, path)
  const position = how === 'hide' ? 'attributes' : how
  const kept = text.trimEnd()
  const closing = /<\/data>$/u.exec(kept) // all changes stand in one element: this one, too
  const before = closing ? kept.slice(0, closing.index).trimEnd() : kept
  const gap = closing ? GAP : ''
  const change = [`<${tag} ${says} position="${position}">`, GAP + insideOf(how), `</${tag}>`].map((line) => gap + line).join('\n')
  const start = before ? `${before}\n` : ''
  return { text: `${start}${change.replace(CARET, '')}\n${closing ? '</data>\n' : ''}`, caret: start.length + change.indexOf(CARET) }
}
