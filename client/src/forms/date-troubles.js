// What keeps a record from being saved although all of it is filled in: a day outside those its view allows, and an end before
// its start. Only what was changed is looked at: an old record with an old day can still be saved.
import { limitTrouble, orderTrouble, otherDateOf } from '../fields/date-options.js'
import { DAYS } from '../fields/looks.js'
import { sameValue } from '../shared/format.js'
import { holds } from '../views/pyexpr.js'
import { shownFields } from './editing.js'

// What is wrong among the days that stand in these places ({ attrs } of each <field>), as the name of the field and what to
// tell; null for nothing. `original` holds the values as they were, and is empty for a new record; `names` is what the conditions
// may name, more than the values for a line.
export function troubledDate(places, fields, values, original, names = values) {
  const isChanged = (name) => !sameValue(values[name], original[name], fields[name])
  const isDay = (name) => Object.hasOwn(fields, name) && DAYS.includes(fields[name].type)
  for (const attrs of places.filter((one) => isDay(one.name) && !fields[one.name].readonly && !holds(one.readonly, names))) {
    const field = fields[attrs.name]
    const other = otherDateOf(attrs)
    const hasOther = Boolean(other) && isDay(other.name) && fields[other.name].type === field.type
    const ends = [attrs.name, ...(hasOther ? [other.name] : [])].filter(isChanged)
    const past = ends.map((name) => ({ name, text: limitTrouble({ ...attrs, name }, fields[name], values) })).find((one) => one.text)
    const turned = hasOther && ends.length ? orderTrouble(attrs, field, values) : ''
    if (past || turned) {
      const { name, text } = past || { name: attrs.name, text: turned }
      return { name, words: `${fields[name].label}: ${text}` }
    }
  }
  return null
}

// The same for the fields a view shows with these values.
export const troubledIn = (arch, fields, values, original) => troubledDate([...shownFields(arch, values).values()].flat(), fields, values, original)
