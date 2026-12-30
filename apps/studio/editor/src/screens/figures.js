// Charts, pivot tables, calendars, timelines and the columns of a board: what each is drawn from, and the changes that make one out of another.
// `state`: { attrs: { type: 'bar' }, fields: [{ name, type, interval }] }.
import { partName, partsOf } from '@client/charts/measures.js'
import { findAll } from '@client/views/xml.js'
import { isNumber } from '@client/shared/format.js'
import { t } from '@client/shared/texts.js'
import { added } from './changes.js'
import { placeOf } from './places.js'
import { same } from '../kit/written.js'

const GROUPS = ['char', 'boolean', 'selection', 'many2one', 'many2many', 'integer', 'date', 'datetime']
const isDate = (field) => ['date', 'datetime'].includes(field.type)
// Both ends are days, or both are moments: the server takes no mixture.
const endsLike = (field, attrs, fields) => isDate(field) && field.type === fields[attrs.date_start]?.type
const groups = (field) => field.sortable && GROUPS.includes(field.type)
const adds = (field) => field.sortable && isNumber(field) && !['id', 'sequence', 'color'].includes(field.name)
const tints = (field) => ['many2one', 'selection'].includes(field.type)
const shows = (field) => !['one2many', 'binary', 'image'].includes(field.type)
const SCALES = [['day', t('Day')], ['week', t('Week')], ['month', t('Month')], ['year', t('Year')]]
const usualMonth = 'month'

// For each kind of screen: `choices` are attributes of it, `lists` its fields by their type. `of`: which fields fit; `most`: how many; `when`: a choice
// that says something only then.
export const FIGURES = {
  kanban: {
    choices: [
      { name: 'default_group_by', label: t('A column for each'), of: (field) => groups(field) && !isDate(field), none: t('No columns') },
      { name: 'highlight_color', label: t('Coloured by'), of: (field) => field.type === 'integer' && /color/u.test(field.name), none: t('No colour') },
    ],
    lists: [], // a card is arranged by hand, as a form is
  },
  graph: {
    choices: [
      { name: 'type', label: t('Shown as'), usual: 'bar', values: [['bar', t('Bars')], ['line', t('A line')], ['pie', t('A pie')]] },
      { name: 'stacked', label: t('Colours of one bar'), usual: '', values: [['', t('On top of each other')], ['0', t('Side by side')]], when: (state) => state.attrs.type === 'bar' && state.fields.filter((field) => field.type === '').length > 1 },
      { name: 'order', label: t('Order'), usual: '', values: [['', t('As they come')], ['desc', t('Largest first')], ['asc', t('Smallest first')]] },
    ],
    lists: [
      { type: '', label: t('One bar for each'), and: t('and in colours for each'), of: groups, most: 2 },
      { type: 'measure', label: t('How high it is'), none: t('How many there are'), of: adds, most: 1 },
    ],
  },
  pivot: {
    choices: [],
    lists: [
      { type: 'row', label: t('A row for each'), of: groups, most: 4 },
      { type: 'col', label: t('A column for each'), of: groups, most: 4 },
      { type: 'measure', label: t('What is added up'), none: t('How many there are'), of: adds, most: 6 },
    ],
  },
  calendar: {
    choices: [
      { name: 'date_start', label: t('Begins'), of: isDate, needed: true },
      { name: 'date_stop', label: t('Ends'), of: endsLike, none: t('No end') },
      { name: 'color', label: t('A colour for each'), of: tints, none: t('All in one colour') },
      { name: 'mode', label: t('Opens with a'), usual: usualMonth, values: SCALES },
    ],
    lists: [{ type: '', label: t('Shown on each'), of: shows, most: 12 }],
  },
  gantt: {
    choices: [
      { name: 'date_start', label: t('Begins'), of: isDate, needed: true },
      { name: 'date_stop', label: t('Ends'), of: endsLike, needed: true },
      { name: 'default_group_by', label: t('A row for each'), of: groups, none: t('No groups') },
      { name: 'color', label: t('A colour for each'), of: tints, none: t('All in one colour') },
      { name: 'default_scale', label: t('Opens with a'), usual: usualMonth, values: SCALES },
    ],
    lists: [{ type: '', label: t('Shown on each'), of: shows, most: 12 }],
  },
}

// The state with a choice made anew; an end that no longer fits the beginning gives way to one that does, or to none.
export function chosen(kind, state, name, value, fields) {
  const attrs = { ...state.attrs, [name]: value }
  const end = FIGURES[kind].choices.find((choice) => choice.name === 'date_stop')
  if (end && attrs.date_stop && !endsLike(fields[attrs.date_stop], attrs, fields)) {
    const other = end.needed && Object.values(fields).find((field) => field.name !== attrs.date_start && endsLike(field, attrs, fields))
    attrs.date_stop = other ? other.name : ''
  }
  return { ...state, attrs }
}

// Whether the whole screen is drawn from its fields, so that there is nothing on it to take up.
export const isDrawn = (kind) => Boolean(FIGURES[kind] && FIGURES[kind].lists.length)
// The changes that are none of these choices.
export const besides = (kind, changes) => changes.filter((one) => !(one.do === 'set' && one.what.tag === kind))

// A field a chart only keeps out of its menus (invisible) is none of those it is drawn from.
const drawn = (arch) => findAll(arch, 'field').filter((node) => node.attrs.invisible !== '1')

export function stateOf(kind, arch, fields) {
  const { choices, lists } = FIGURES[kind]
  const typed = lists.some((list) => list.type)
  // A chart takes a number that says nothing of its type for what is added up.
  const typeOf = ({ attrs }) => (typed ? attrs.type || (fields[attrs.name] && isNumber(fields[attrs.name]) ? 'measure' : lists[0].type) : '')
  return {
    attrs: Object.fromEntries(choices.map(({ name, usual = '' }) => [name, arch.attrs[name] || usual])),
    fields: (lists.length ? drawn(arch) : []).map((node) => {
      const parts = fields[node.attrs.name] ? partsOf(fields[node.attrs.name]) : []
      return { name: node.attrs.name, type: typeOf(node), interval: typed && parts.length ? node.attrs.interval || usualMonth : '' }
    }),
  }
}

// The changes, as homes, that make the shipped screen the one of this state; none where it is that already.
export function changesTo(kind, shipped, state, fields, changesNow) {
  const was = stateOf(kind, shipped, fields)
  const root = placeOf(shipped, shipped)
  const set = Object.entries(state.attrs).filter(([name, value]) => value !== was.attrs[name])
  const changes = [...(isDrawn(kind) ? [] : besides(kind, changesNow)), ...set.map(([attribute, value]) => ({ do: 'set', what: root, attribute, value }))]
  if (!isDrawn(kind) || same(was.fields, state.fields)) {
    return changes
  }
  const without = drawn(shipped).map((node) => ({ do: 'remove', what: placeOf(shipped, node) }))
  const put = (list, { name, type, interval }) => added(list, { tag: 'field', name }, 'inside', root, { ...(type ? { type } : {}), ...(interval ? { interval } : {}) })
  return state.fields.reduce(put, [...changes, ...without])
}

// What the one does that the other does not, as sentences.
export function figureSentences(kind, before, after, fields) {
  const { choices, lists } = FIGURES[kind]
  const labelOf = (name) => (fields[name] ? fields[name].label : name)
  const called = ({ name, interval }) => (interval ? `${labelOf(name)} (${partName(interval)})` : labelOf(name))
  const valueOf = (choice, value) => (choice.values ? choice.values.find(([one]) => one === value)?.[1] : value ? labelOf(value) : choice.none) || value
  const typesIn = (state, type) => state.fields.filter((one) => one.type === type)
  return [
    ...choices.filter(({ name }) => before.attrs[name] !== after.attrs[name]).map((choice) => `${choice.label}: ${valueOf(choice, after.attrs[choice.name])}`),
    ...lists
      .filter(({ type }) => !same(typesIn(before, type), typesIn(after, type)))
      .map((list) => `${list.label}: ${typesIn(after, list.type).map(called).join(', ') || list.none || t('nothing')}`),
  ]
}
