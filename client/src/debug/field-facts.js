// The facts of one field of a screen, as the debug card tells them: what the server described of the
// field and what the view wrote on its <field> element. It asks the server nothing: all is given.
import { formatValue } from '../shared/format.js'
import { t } from '../shared/texts.js'

// The conditions a view may write on a field, in the order the card tells them; their labels say they are the view's.
const CONDITIONS = [
  ['invisible', 'view.invisible', 'Invisible'],
  ['readonly', 'view.readonly', 'Readonly in view'],
  ['required', 'view.required', 'Required in view'],
  ['domain', 'view.domain', 'Domain'],
  ['context', 'view.context', 'Context'],
  ['groups', 'view.groups', 'Groups'],
]

// The attributes of the <field> element; a whole view node, as xml.js reads it, is accepted too.
function viewAttrsOf(attrs) {
  return attrs && typeof attrs === 'object' && attrs.attrs && typeof attrs.attrs === 'object' ? attrs.attrs : attrs || {}
}

// How a screen draws the field: the view's widget, else the one a file field brings, else the tags of a many2many.
function widgetOf(field, view) {
  return view.widget || field.file || (field.type === 'many2many' ? 'many2many_tags' : '')
}

// A default as a new record would show it; null and an empty text still say they are the default.
function defaultText(value, field) {
  if (value === null || value === undefined) {
    return 'null'
  }
  const shown = formatValue(value, field)
  return shown === '' ? JSON.stringify(value) : field.type === 'boolean' ? t(shown) : shown
}

// The choices as "value: label" pairs in the server's order.
function choicesText(field) {
  return field.selection
    .map((choice) => (choice.label ? `${choice.value}: ${choice.label}` : String(choice.value)))
    .join(', ')
}

// What the server says only where it is so, and what it lists.
const yes = (value) => (value ? t('Yes') : '')
const joined = (value) => (Array.isArray(value) ? value.join(', ') : '')

// What a view wrote: 0 and False say something too.
const writtenText = (value) => (value === null || value === undefined ? '' : String(value))

// Whether a computed field is kept: asked of no other, and not where the server does not say.
function storedText({ computed, stored }) {
  if (!computed || typeof stored !== 'boolean') {
    return ''
  }
  return stored ? t('Yes') : t('No')
}

// The facts of one field, in order, each only when there is something to tell.
export function fieldFacts(field, attrs, model) {
  const described = field || {}
  const view = viewAttrsOf(attrs)
  const facts = [
    ['name', t('Field'), described.name],
    ['model', t('Model'), model],
    ['type', t('Type'), described.type],
    ['widget', t('Widget'), widgetOf(described, view)],
    ['link', t('Links to'), described.model],
    ['field.domain', t('Field domain'), described.domain],
    ['field.context', t('Field context'), described.context],
    ['choices', t('Choices'), Array.isArray(described.selection) && choicesText(described)],
    ['required', t('Required'), yes(described.required)],
    ['readonly', t('Readonly'), yes(described.readonly)],
    ['computed', t('Computed'), yes(described.computed)],
    ['stored', t('Stored'), storedText(described)],
    ['depends', t('Depends on'), joined(described.depends)],
    ['related', t('Related'), described.related],
    ['kept_on', t('Kept on'), described.kept_on],
    ['size', t('Size'), described.size],
    ['digits', t('Digits'), typeof described.digits === 'number' && described.digits >= 0 && String(described.digits)],
    ['default', t('Default'), Object.hasOwn(described, 'default') && defaultText(described.default, described)],
    ...CONDITIONS.map(([name, key, label]) => [key, t(label), writtenText(view[name])]),
    ['apps', t('Apps'), joined(described.apps)], // the server sends them to whoever may know them
    ['help', t('Help'), view.help || described.help],
  ]
  return facts.filter(([, , value]) => value).map(([key, label, value]) => ({ key, label, value: String(value) }))
}
