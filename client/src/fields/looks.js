// The looks a view asks for by name (widget="...") that only some types of field have, and how a value reads with them. The server
// refuses a view that asks for one on another type (CheckWidget in src/views/ViewChecks.cpp); a field of such a type is drawn
// here as if nothing had been asked for.
import { formatValue, hoursText } from '../shared/format.js'
import { currencyIn } from '../shared/money.js'
import { t } from '../shared/texts.js'
import { optionsOf } from '../views/views.js'
import { dayText } from './date-options.js'
import { percentText } from './shares.js'

export const DAYS = ['date', 'datetime']
export const LINKS = ['url', 'email', 'phone']
export const COPIES = ['CopyClipboardChar', 'CopyClipboardText']
export const CHOICES = ['radio', 'selection_badge', 'many2many_checkboxes']

const LINE = ['char']
const WORDS = ['char', 'text']
const NUMBER = ['integer', 'float']
const ONE_OF = ['selection', 'many2one']
const TYPES = new Map(Object.entries({
  url: LINE,
  email: LINE,
  phone: LINE,
  CopyClipboardChar: WORDS,
  CopyClipboardText: WORDS,
  boolean_toggle: ['boolean'],
  percentage: NUMBER,
  progressbar: NUMBER,
  radio: ONE_OF,
  selection_badge: ONE_OF,
  many2many_checkboxes: ['many2many'],
  daterange: DAYS,
}))

// The one of these looks a field is drawn with; '' for none.
export const lookOf = (attrs, field) => ((TYPES.get(attrs.widget) || []).includes(field.type) ? attrs.widget : '')

// How a value of a record reads, by its type, its look and the options of its view: "8:30", "12.5 %", "12/2026", "$ 5.00".
export function textOfValue(value, field, attrs, record) {
  if (attrs.widget === 'float_time') {
    return hoursText(value)
  }
  if (lookOf(attrs, field) === 'percentage') {
    return percentText(value, field.digits)
  }
  if (DAYS.includes(field.type)) {
    return dayText(value, field, attrs)
  }
  const text = formatValue(value, field, 'second', currencyIn(field, record))
  return field.type === 'boolean' ? t(text) : text
}

// The number at which a bar is full (options="{'max_value': 200}", or the name of a field with it): undefined where the view says
// none, and null where the field it names has no such number or is kept from the person: there is no bar to draw then.
export function mostOf(attrs, record) {
  const { max_value: most } = optionsOf(attrs)
  if (typeof most !== 'string') {
    return most
  }
  const named = record && record[most]
  return named > 0 ? named : null
}
