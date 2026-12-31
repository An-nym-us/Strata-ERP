// What a record's card on a phone shows, worked out from the columns its list view has, and never from which model it is:
// its name large, up to three telling values under it, and at its right end an amount, a day and its state. The same
// card shows the lines inside a form. A column the person may not see is not in the view, so it is not here either.
import { isMany, isNumber, precisionOf } from '../shared/format.js'

export const MOST_FACTS = 3 // values under the name; what is left out is in the record

const PICTURES = ['image', 'avatar']
const PEOPLE = ['many2one_avatar_user', 'many2many_avatar_user']
const STATES = ['badge', 'label_selection', 'statusbar', 'state_selection', 'project_task_state_selection']
const HANDLES = ['handle', 'color_picker', 'kanban_color_picker'] // to work with in a table; they tell nothing on a card
const SPEAKS = ['email', 'phone', 'url'] // a value that says itself what it is

const widgetOf = (column) => column.node.attrs.widget || ''
const isPicture = (column) => PICTURES.includes(widgetOf(column)) || column.field.file === 'image'
const isDecorated = (column) => Object.keys(column.node.attrs).some((name) => name.startsWith('decoration-'))
const isState = (column) => STATES.includes(widgetOf(column))
const isAmount = (column) => isNumber(column.field) && (column.field.type === 'monetary' || widgetOf(column) === 'monetary' || Boolean(column.sum || column.avg))
const isDay = (column) => ['date', 'datetime'].includes(column.field.type)
const isLong = (column) => ['text', 'html', 'json'].includes(column.field.type)
const isWords = (column) => ['char', 'many2one', 'reference', 'text'].includes(column.field.type) && !isPicture(column)
// What a table shows only to who asks for it (optional="hide", as Odoo writes it) comes after everything else.
const isAside = (column) => column.node.attrs.optional === 'hide'

const firstOf = (columns, ...tests) => {
  for (const test of tests) {
    const found = columns.find(test)
    if (found) {
      return found
    }
  }
  return null
}

// A value that does not say what it is gets its label before it: a number, a day, yes or no, a choice, plain words;
// and a link where another one on the card could be taken for it.
function needsLabel(column, others) {
  const { field } = column
  if (isMany(field) || PEOPLE.includes(widgetOf(column)) || SPEAKS.includes(widgetOf(column)) || SPEAKS.includes(column.name)) {
    return false
  }
  return field.type !== 'many2one' || others.some((other) => other !== column && other.field.type === 'many2one')
}

// `columns` as listColumns (views.js) gives them. Gives { title, picture, amount, day, state, facts: [{ column, label }],
// amountLabel };
// what a view does not have is null; a view of no columns gives a card with nothing on it.
export function cardFields(columns) {
  const picture = columns.find(isPicture) || null
  const usable = columns.filter((column) => column !== picture && !isPicture(column) && !HANDLES.includes(widgetOf(column)))
  if (!usable.length) {
    return { title: null, picture, amount: null, amountLabel: '', day: null, state: null, facts: [] }
  }
  const title = firstOf(usable, (column) => ['name', 'display_name', 'full_name'].includes(column.name), (column) => column.field.required && isWords(column), isWords) || usable[0]
  const rest = usable.filter((column) => column !== title && !isAside(column))
  const amount = firstOf(rest, isAmount)
  const days = rest.filter(isDay)
  const day = days.length === 1 ? days[0] : null // of several days each says which it is, under the name
  // What only wears a colour, such as a day that is past, is the state where nothing says it is one.
  const state = firstOf(rest, isState, isDecorated, (column) => column.field.type === 'selection' && widgetOf(column) !== 'priority')
  const left = rest.filter((column) => ![amount, day, state].includes(column))
  const facts = [...left.filter((column) => !isLong(column)), ...left.filter(isLong), ...usable.filter((column) => column !== title && isAside(column))].slice(0, MOST_FACTS)
  // Money says what it is; another number at the end of a card could be hours or pieces.
  const amountLabel = amount && amount.field.type !== 'monetary' && widgetOf(amount) !== 'monetary' ? amount.label : ''
  return { title, picture, amount, amountLabel, day, state, facts: facts.map((column) => ({ column, label: needsLabel(column, facts) ? column.label : '' })) }
}

// How many lines of text a card of this view is high at the most: its name and the values under it, or what stands at its right.
export const cardLines = (card) => Math.max(1 + card.facts.length, [card.amount || card.title, card.day, card.state].filter(Boolean).length)

// The day of a moment is enough on a card; a view that asks for more (precision="minute") gets it.
export const dayAttrs = (column) => (column.field.type === 'datetime' && precisionOf(column.node.attrs) === 'second' ? { ...column.node.attrs, precision: 'day' } : column.node.attrs)
