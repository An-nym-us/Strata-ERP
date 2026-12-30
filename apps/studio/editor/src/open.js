// The way from the ERP into Studio: the program behind "Edit This Screen" in the bar (views/studio_screens.xml), which opens the very
// screen the person was looking at, and behind the menu entries of apps that add a side to Studio, as "Edit website". It remembers
// where they were for the way back. It arranges nothing: whether they may is the server's to say.
import { rememberPlace } from './way-back.js'

// Those Studio arranges, by the name the address has for each: a form's is the action's number alone (screens/side.js).
const ARRANGED = ['form', 'list', 'kanban', 'graph', 'pivot', 'calendar', 'gantt']

// What was looked at, as Studio's address has it; without an action to go by, Studio asks which screen.
export function addressOf(seen) {
  const action = Number(seen && seen.actionId)
  if (!Number.isSafeInteger(action) || action <= 0) {
    return '#/screens'
  }
  const isNamed = seen.viewType !== 'form' && ARRANGED.includes(seen.viewType)
  return `#/screens/${action}${isNamed ? `.${seen.viewType}` : ''}`
}

// Which side of Studio a screen of the ERP opens, by its tag: "studio.edit" the screens, where one was looked at that very one, and
// "website.edit" the website. Any other tag leads to Studio itself, which shows what the person may arrange.
function placeOf(tag, seen) {
  const [, side] = /^([a-z]+)\.edit$/u.exec(tag) || []
  return side === 'studio' ? addressOf(seen) : `#/${side || ''}`
}

export function mount(_element, { tag, seen, from }) {
  rememberPlace(from)
  location.replace(`/studio${placeOf(tag, seen)}`) // in the place of this step, so that the browser's own "back" works too
}
