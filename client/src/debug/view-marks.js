// Which app's view each element of a screen was written in, and what changed it since: the marks the server puts on the whole
// screen for whoever changes it ("strata-from", "strata-changed", src/views/ViewMarks.h). No screen, no server.
import { walk } from '../views/xml.js'

const FROM = 'strata-from'
const CHANGED = 'strata-changed'
export const OWN = 'own' // the view of a mark that stands for the changes made on the screen itself

// "12:4" as { view: 12, line: 4 }; view 0: made from the fields, by no view.
function markOf(text) {
  const [view, line] = String(text).split(':')
  return { view: view === OWN ? OWN : Number(view) || 0, line: Number(line) || 0 }
}

// Takes the marks off every element of a tree and keeps them beside its attributes: node.marks = { from, changed: [...] }.
export function splitMarks(root) {
  for (const node of root ? [root, ...walk(root)] : []) {
    const { [FROM]: from, [CHANGED]: changed, ...attrs } = node.attrs
    if (from !== undefined || changed !== undefined) {
      node.attrs = attrs
      node.marks = { from: markOf(from || ''), changed: String(changed || '').split(' ').filter(Boolean).map(markOf) }
    }
  }
  return root
}

// The text of a screen without its marks, as an app would write it.
export const withoutMarks = (text) => String(text || '').replace(new RegExp(` (?:${FROM}|${CHANGED})="[^"]*"`, 'gu'), '')

// The one or more views that had to do with an element, the one it was written in first, each once. `views`: { id: { name, app } }.
export function writersOf(marks, views) {
  const seen = new Map()
  for (const { view, line } of marks ? [marks.from, ...marks.changed] : []) {
    const known = views[view] || {}
    if (seen.has(view)) {
      seen.get(view).line = line // the last word it had
    } else {
      seen.set(view, { view, line, own: view === OWN, app: known.app || '', name: known.name || '' })
    }
  }
  return [...seen.values()]
}
