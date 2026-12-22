// What a screen showed of the fields a save changes, as the server's "was" takes it: a link as it
// was read, none as null. Lists of lines are left out, for the server to take each as its own change.
import { isMany } from './format.js'

// The original value of each changed field in `changed`, by field name. A list of records keeps no
// single value to compare, so it sends nothing.
export function valuesAsShown(changed, original, fields) {
  const shown = {}
  for (const name of Object.keys(changed)) {
    const field = fields[name]
    if (!field || isMany(field)) {
      continue
    }
    shown[name] = original[name] === undefined ? null : original[name]
  }
  return shown
}
