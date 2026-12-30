// The program behind "Edit This Screen" in the bar (views/studio_screens.xml): opens in Studio the screen the person was
// looking at, and remembers where that was for the way back. It arranges nothing: whether they may is the server's to say.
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

export function mount(_element, { seen, from }) {
  rememberPlace(from)
  location.replace(`/studio${addressOf(seen)}`) // in the place of this step, so that the browser's own "back" works too
}
