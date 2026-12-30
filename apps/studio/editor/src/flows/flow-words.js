// An automation in words: on its cards, for "Review and publish", and for whoever is read to instead of shown.
import { formatValue } from '@client/shared/format.js'
import { operatorsFor } from '@client/search/conditions.js'
import { t } from '@client/shared/texts.js'
import { whatChanged } from '../dashboards/words.js'
import { same } from '../kit/written.js'
import { numberOf, placeOf, stepsIn } from './flow-changes.js'
import { isUnsaid } from './flow-fields.js'

// The kinds of step, with the icon and the colour of their cards.
export const KINDS = [
  { does: 'ask', icon: 'question', tone: '--series-4', label: t('Question'), hint: t('Goes one way or the other') },
  { does: 'set', icon: 'text', tone: '--series-7', label: t('Change a field'), hint: t('Of the record it is about') },
  { does: 'tell', icon: 'bell', tone: '--series-3', label: t('Tell a colleague'), hint: t('With a short message') },
  { does: 'email', icon: 'mail', tone: '--series-1', label: t('Send an email'), hint: t('To the contact of the record') },
  { does: 'stop', icon: 'stop', tone: '--series-rest', label: t('Stop here'), hint: t('Nothing after it is done') },
]
export const START = { does: 'start', icon: 'play', tone: '--series-3', label: t('Starts when') }
export const kindOf = (step) => KINDS.find((kind) => kind.does === step.do)

// `names` in all that follows says what things are called: { records, field(path): { label, type, ... } or null, person(id),
// template(id) }.
const labelOf = (path, names) => names.field(path)?.label || t('a field that is not there')
const isEmpty = (value) => value === null || value === undefined || value === ''

// A fixed value, as people read it.
export function valueWords(value, field, names) {
  if (isEmpty(value) || (value === false && field?.type !== 'boolean')) {
    return t('empty')
  }
  if (field?.type === 'boolean') {
    return value ? t('yes') : t('no')
  }
  return ['many2one', 'many2many', 'one2many'].includes(field?.type) && Number.isInteger(value) ? names.person(value, field.model) : formatValue(value, field || {}, 'minute')
}

// Conditions in words where they are plain ones that all have to hold; "" where they are more than that.
export function rulesWords(rules, names) {
  const words = rules.map((rule) => {
    const field = Array.isArray(rule) && typeof rule[0] === 'string' ? names.field(rule[0]) : null
    const [, op, value] = field ? rule : []
    const way = field && operatorsFor(field).find((one) => one.op === op && ('fixed' in one ? one.fixed === (value ?? false) : !isEmpty(value) && value !== false && !one.branch))
    if (!way) {
      return ''
    }
    // What is typed is a text as it stands, also where a link is asked: "name contains" is about no one record.
    const said = 'fixed' in way ? '' : way.value === 'text' ? `"${value}"` : [value].flat().map((one) => valueWords(one, field, names)).join(', ')
    return `${field.label} ${way.label()} ${said}`.trim()
  })
  return words.every(Boolean) ? words.join(` ${t('and')} `) : ''
}
export const onlyWords = (rules, names) => (rules.length ? t('Only when {0}', rulesWords(rules, names) || t('your rules fit')) : '')

// What has to change for the automation to start, in words. `field`: the one that is watched, nothing where any change counts.
function changeWords(start, field, names) {
  if (!start.field) {
    return t('One is changed')
  }
  const [from, to] = ['from', 'to'].map((key) => (field && start[key] !== null ? valueWords(start[key], field, names) : ''))
  const name = labelOf(start.field, names)
  if (from && to) {
    return t('{0} goes from {1} to {2}', name, from, to)
  }
  return to ? t('{0} becomes {1}', name, to) : from ? t('{0} is no longer {1}', name, from) : t('{0} is changed', name)
}
export function startWords(start, names) {
  const what = start.on === 'made' ? t('A new one is made') : changeWords(start, start.field && names.field(start.field), names)
  return `${names.records}: ${what}`
}

function valueOf(value, field, names) {
  if (isUnsaid(value)) {
    return t('(not said yet)')
  }
  if ('field' in value) {
    return t('what {0} says', labelOf(value.field, names))
  }
  if ('today' in value) {
    return value.today === 0 ? t('today') : value.today > 0 ? t('{0} days from today', value.today) : t('{0} days before today', -value.today)
  }
  return 'owner' in value ? t('whoever it works as') : valueWords(value.is, field, names)
}
const becomes = ({ name, value }, names) => t('{0} becomes {1}', labelOf(name, names), valueOf(value, names.field(name), names))

// A text with its fields by their names: "Call [Customer: Name] today."
export const textWords = (text, names) => text.replace(/\{\{([^{}]*)\}\}/gu, (_, path) => `[${labelOf(path, names)}]`)

// What stands on a card: { title, more }.
export function cardWords(step, names) {
  const { label } = kindOf(step)
  switch (step.do) {
    case 'ask': {
      const rules = rulesWords(step.if, names)
      const title = step.name.trim()
      return { title: title || rules || label, more: step.if.length ? rules ? title && title !== rules ? rules : '' : t('By your rules') : t('Say what is asked.') }
    }
    case 'set':
      return { title: label, more: step.fields.map((one) => becomes(one, names)).join(', ') || t('Say which field changes.') }
    case 'tell': {
      const people = step.who.map((one) => ('user' in one ? names.person(one.user, 'res.users') : labelOf(one.field, names)))
      return { title: people.length ? t('Tell {0}', people.join(', ')) : label, more: textWords(step.text, names).trim() || t('Write what they are told.') }
    }
    case 'email':
      return { title: step.template ? t('Send "{0}"', names.template(step.template)) : label, more: step.to.field ? t('To: {0}', labelOf(step.to.field, names)) : t('Say which contact gets the email.') }
    default:
      return { title: label, more: '' }
  }
}
export const calledSo = (step, names) => cardWords(step, names).title

// The parts of a step that can be others than before, in words.
const PARTS = [[['name'], t('what is asked')], [['if'], t('when it is yes')], [['who'], t('who is told')], [['text'], t('what they are told')], [['to'], t('who gets the email')], [['template'], t('which email')]]
// What is another in a step than it was, in words: of the fields it changes each by itself.
function newIn(old, step, names) {
  if (step.do === 'set') {
    const valueIn = (one, name) => one.fields.find((field) => field.name === name)?.value
    const said = step.fields.filter(({ name, value }) => !same(valueIn(old, name) || null, value)).map((one) => becomes(one, names))
    const gone = old.fields.filter(({ name }) => !valueIn(step, name)).map(({ name }) => t('{0} is left as it is', labelOf(name, names)))
    return [...said, ...gone].join(', ') || t('the order of its fields')
  }
  return whatChanged(old, step, PARTS).join(', ')
}

// What a draft changes. `isNew`: it was never published; `name`: what the automation is called.
export function sentences(was, now, names, { isNew, name }) {
  const [before, after] = [was, now].map((flow) => new Map(stepsIn(flow.steps).map(({ step }) => [step.id, step])))
  const own = (step) => ({ ...step, yes: null, no: null }) // what stands within a question is told by itself
  const numbered = (flow, step) => t('Step {0}, "{1}"', numberOf(flow, step.id), calledSo(step, names))
  const stays = [...after.values()].filter((step) => before.has(step.id))
  // A step has moved when another one stands before it now, of those that were there and still are.
  const beforeIt = (flow, others, id) => {
    const { list, at } = placeOf(flow, id)
    const row = stepsIn(flow.steps).filter((one) => one.list === list && one.at < at && others.has(one.step.id))
    return `${list} ${row.at(-1)?.step.id || ''}`
  }
  return [
    ...(isNew ? [t('The automation "{0}" starts to work', name)] : []),
    ...(isNew || !same(was.start, now.start) ? [t('Starts when: {0}', [startWords(now.start, names), onlyWords(now.start.only, names)].filter(Boolean).join('. '))] : []),
    ...[...after.values()].filter((step) => !before.has(step.id)).map((step) => t('{0} added', numbered(now, step))),
    ...[...before.values()].filter((step) => !after.has(step.id)).map((step) => t('"{0}" taken out', calledSo(step, names))),
    ...stays.filter((step) => !same(own(before.get(step.id)), own(step))).map((step) => t('{0} changed: {1}', numbered(now, step), newIn(before.get(step.id), step, names))),
    ...stays.filter((step) => beforeIt(was, after, step.id) !== beforeIt(now, before, step.id)).map((step) => t('{0} moved', numbered(now, step))),
  ]
}

const toldWords = ({ name, told }) => (told ? t('{0} would be told.', name) : name ? t('{0} may not see this record, so nothing would be said to them.', name) : t('Nobody is there to be told.'))
// What a try came to, a line for each card of its path (pathOf).
export function triedWords(flow, told, path, names) {
  const saidOf = (id) => told.said.find((one) => one.step === id) || {}
  return path.map(({ id, how }) => {
    if (id === 'start') {
      return how === 'done' ? t('This record fits what it starts with.') : t('This record does not fit "Only when", so it would not start. What follows is tried all the same.')
    }
    const { step } = placeOf(flow, id)
    const head = `${numberOf(flow, id)}. ${calledSo(step, names)}`
    if (how === 'failed') {
      return `${head}: ${t('It would end here.')} ${told.trouble.why}`
    }
    const said = saidOf(id)
    const more = { ask: () => (how === 'yes' ? t('Yes') : t('No')), set: () => said.fields.map((one) => t('{0} becomes {1}', labelOf(one.name, names), one.value || t('empty'))).join(', '), tell: () => said.people.map(toldWords).join(' '), email: () => (said.address ? t('It would go to {0}, {1}.', said.to, said.address) : t('There is no email address, so nothing would be sent.')), stop: () => t('It ends here.') }
    return `${head}: ${more[step.do]()}`
  })
}

// What would have been said, as it reads: [{ step, head: to whom, subject, text }].
export const lettersOf = (told) =>
  told.said.flatMap(({ step, people, to, address, subject = '', text }) => {
    const names = people ? people.filter((one) => one.told).map((one) => one.name) : address ? [`${to}, ${address}`] : []
    return names.length ? [{ step, head: t('To {0}', names.join(', ')), subject, text }] : []
  })
