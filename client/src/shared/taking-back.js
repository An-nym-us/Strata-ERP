// Undo of a change on records: what a save itself changed on them, and nothing of what others saved before it or since.
import { api } from '../server/api.js'
import { isMany, sameValue, toServer } from './format.js'
import { valuesAsShown } from './shown-values.js'

// Odoo's commands that exchange links and leave the others of a list alone, also those somebody else put there meanwhile.
export const exchange = (put, taken) => [...put.map((id) => [4, id]), ...taken.map((id) => [3, id])]

// What takes a saved change back. `before` and `after`: the record as the save itself found and left it, so whatever is
// different between them the save did, by its values or by what the server works out from them, and nobody else. With `was`,
// for the server to refuse it where somebody changed one of these again. `after` is missing when the change took the record
// out of the person's sight: then only what was written goes back, if the server lets them.
export function takenBack({ id, values }, before, after, fields) {
  const mayGo = (name) => Object.hasOwn(fields, name) && !fields[name].readonly && fields[name].type !== 'one2many'
  const names = after ? Object.keys(before).filter((name) => mayGo(name) && !sameValue(before[name], after[name], fields[name])) : Object.keys(values)
  const back = {}
  for (const name of names) {
    if (after && isMany(fields[name])) {
      back[name] = exchange(before[name].filter((one) => !after[name].includes(one)), after[name].filter((one) => !before[name].includes(one)))
    } else {
      back[name] = toServer(before[name], fields[name])
    }
  }
  return { id, values: back, ...(after ? { was: valuesAsShown(back, after, fields) } : {}) }
}

// Carries out `call` ([model, action, body]), which makes `changes` ([{ id, values }]), and gives what takes each of them back.
// The records are read in the same transaction right before and right after, `names` of them and what is changed: what others
// saved while the screen was behind, or save from now on, is no part of the change and never taken back with it.
export async function saveToTakeBack(call, changes, names, fields) {
  const wanted = [...new Set([...names, ...changes.flatMap((one) => Object.keys(one.values))])]
  const read = [call[0], 'search', { domain: [['id', 'in', changes.map((one) => one.id)]], fields: wanted, limit: 0, active_test: false }]
  const got = await api.together([read, call, read])
  // review: that the readings and the save are one transaction, and what is taken back of a record missing from the first or the last
  const [before, after] = [got[0], got[2]].map(({ records }) => new Map(records.map((record) => [record.id, record])))
  return changes.map((change) => takenBack(change, before.get(change.id), after.get(change.id), fields))
}
