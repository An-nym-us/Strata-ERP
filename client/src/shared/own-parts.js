// The parts of a screen that an editor of screens (the Studio) draws in its own way: it hands them over by name, and whoever
// draws one of them asks here for it. A part imports every other it draws by itself.
import { inject } from 'vue'

const HANDED_OVER = Symbol('parts handed over')
const NAMES = ['ChatterPanel', 'FormNode', 'KanbanNode']

// Gives the Vue application `app` its own `parts`, { name: component }, in the place of the client's.
export function handOverParts(app, parts) {
  const unknown = Object.keys(parts).find((name) => !NAMES.includes(name))
  if (unknown) {
    throw new Error(`${unknown} is no part an application may put its own in the place of: ${NAMES.join(', ')}`)
  }
  app.provide(HANDED_OVER, parts)
}

// For a component's setup(): the part `name` that was handed over, or `own` where none was. A part that draws itself again
// gives its own name as `own`.
export const partFor = (name, own) => inject(HANDED_OVER, {})[name] || own
