// Which fields a step can read and change, and by which ways one gets its value. The server refuses what does not fit
// (FlowValues.h); this only offers what will do.
import { fromBox, toBox } from '@client/server/moments.js'
import { t } from '@client/shared/texts.js'
import { stepsIn } from './flow-changes.js'

const PLAIN = ['boolean', 'integer', 'float', 'monetary', 'char', 'text', 'selection', 'date', 'datetime', 'many2one']
const TEXTS = ['char', 'text']
const DECIMALS = ['float', 'monetary']
const MOMENTS = ['date', 'datetime']

const byLabel = (one, other) => one.label.localeCompare(other.label)
export const readable = (fields) => Object.values(fields).filter((field) => field.searchable && PLAIN.includes(field.type)).sort(byLabel)
export const linksTo = (fields, model) => readable(fields).filter((field) => field.type === 'many2one' && field.model === model)
export const settable = (fields, names) => names.map((name) => fields[name]).filter(Boolean).sort(byLabel)

// Whether what one field holds can be put into another.
export function fitsInto(field, from) {
  if (field.type === 'many2one') {
    return from.type === 'many2one' && from.model === field.model
  }
  return from.type === field.type || (TEXTS.includes(field.type) && TEXTS.includes(from.type)) || (DECIMALS.includes(field.type) && (DECIMALS.includes(from.type) || from.type === 'integer'))
}

// Nothing was said of a value yet. A draft keeps it so, and the server neither tries nor publishes it (FlowCheck.cpp): what somebody
// forgot is never taken for an empty value, which is { is: null }.
const UNSAID = { field: '' }
export const isUnsaid = (value) => value.field === ''
// The fields a flow changes of which that is so, in the order of its steps: [{ id: of the step, name }].
export const unsaidIn = (flow) => stepsIn(flow.steps).flatMap(({ step }) => (step.do === 'set' ? step.fields.filter(({ value }) => isUnsaid(value)).map(({ name }) => ({ id: step.id, name })) : []))

// The ways a field gets its value: [[key, words], ...]. `fields`: of the record.
export function waysFor(field, fields) {
  return [
    ['is', t('What I say here')],
    ...(field.required || field.type === 'boolean' ? [] : [['empty', t('Empty: what stood in it is gone')]]),
    ...(readable(fields).some((one) => one.name !== field.name && (one.type === 'many2one' || fitsInto(field, one))) ? [['field', t('What another field says')]] : []),
    ...(MOMENTS.includes(field.type) ? [['today', t('A day, counted from today')]] : []),
    ...(field.type === 'many2one' && field.model === 'res.users' ? [['owner', t('Whoever the automation works as')]] : []),
  ]
}
// `chosen`: the way that was picked where nothing is said by it yet.
export const wayOf = (value, chosen = 'is') => (isUnsaid(value) ? chosen : value.is === null ? 'empty' : Object.keys(value)[0])

// What a field becomes to begin with, by a way.
export const begunBy = (way) => ({ is: UNSAID, empty: { is: null }, field: UNSAID, today: { today: 0 }, owner: { owner: true } })[way]

// A fixed value in a box to type in, and back: a moment stands on the person's clock, and an empty box says nothing (null).
export const BOXES = { char: 'text', text: 'text', integer: 'number', float: 'number', monetary: 'number', date: 'date', datetime: 'datetime-local' }
export const inBox = (value, field) => (value === null ? '' : field.type === 'datetime' ? toBox(value) : value)
export function outOfBox(typed, field) {
  if (typed === '') {
    return null
  }
  if (field.type === 'datetime') {
    return fromBox(typed)
  }
  if (BOXES[field.type] === 'number') {
    return field.type === 'integer' ? Math.round(Number(typed)) : Number(typed)
  }
  return typed
}
