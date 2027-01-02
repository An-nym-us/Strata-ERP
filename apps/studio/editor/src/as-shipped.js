// What becomes of a screen, a document or the menu of a shipped app when it is brought back as the app ships it: what goes, and what
// more people see then. Only a thing whose draft knows what was shipped (kit/draft.js) can be brought back so.
import { t } from '@client/shared/texts.js'
import { calledSo } from './apps/words.js'
import { same } from './kit/written.js'
import { comesAlong, isAbout, isCount, isKeeping } from './screens/changes.js'
import { asHomes } from './screens/homes.js'

const FIRST = 8 // names of each list

// What a part is called in "Review and publish", also one that is off the screen by now.
function calledIn(screen, changes, home) {
  const own = (home.added && !screen.nodeOf(home) && changes.find((one) => one.attribute === 'string' && isAbout(one, home))?.value) || screen.nameAt(home)
  return home.lines ? t('{0} ({1})', own, calledIn(screen, changes, { tag: 'field', name: home.lines, nth: 1 })) : own
}

// { names: the first of them, more: how many are left out }, each once.
const listOf = (names) => {
  const all = [...new Set(names)]
  return { names: all.slice(0, FIRST), more: Math.max(0, all.length - FIRST) }
}

// What goes when this content does: { count: how many changes, seen: what more people see then, gone: what was added }. What only names
// a smart button of the engine's, and the bar or the box that came along with a button, nobody asked for by itself.
export function takenOff(side, content) {
  if (!Array.isArray(content)) { // the menu of an app
    const entries = content?.entries || []
    return { count: entries.length, seen: listOf([]), gone: listOf(entries.map((entry) => calledSo(entry.label))) }
  }
  const changes = asHomes(side.shipped, content).filter((one) => !isCount(one) && !(one.do === 'add' && one.what && comesAlong(one.what)))
  const called = (list) => listOf(list.map((one) => calledIn(side, changes, one.what)))
  const about = changes.filter((one) => one.what) // a bar over the columns is about no part
  return { count: changes.length, seen: called(about.filter((one) => isKeeping(one) && !one.what.added)), gone: called(about.filter((one) => one.do === 'add')) }
}

// Whether the draft takes back all that is published.
export const isAllPutBack = ({ shipped, content, published }) => Boolean(shipped) && same(content, shipped) && !same(published.content, shipped)
