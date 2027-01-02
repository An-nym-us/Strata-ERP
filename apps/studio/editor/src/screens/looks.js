// How a field can look on a screen: which looks fit its kind, and where. Their words are in changes.js, for the history says them too;
// their small pictures are in LookPicture.vue.
import { isMany, precisionOf } from '@client/shared/format.js'
import { t } from '@client/shared/texts.js'
import { LOOKS, isAlways } from './changes.js'
import { STEPS_ROW, parentsOf, placeOf } from './places.js'

const ALL = ['form', 'lines', 'list', 'kanban']
const READ = ['list', 'kanban'] // where a value is read and not typed
const MOST_ROUND = 8 // buttons below each other
const MOST_STARS = 6 // choices: one is for no star

const isOf = (...types) => (field) => types.includes(field.type) && !field.file
const isChoiceOf = (least, most) => (field) => field.type === 'selection' && (field.selection || []).length >= least && field.selection.length <= most

// Each look the server takes (Settings in Changes.cpp), in the order they are offered. `on`: "form", "lines" (a column of the lines on
// one), "list", "kanban" (a card) and "top", the bar at the top of a form or the second row of steps; `seen`: nobody can type in it. The
// grip of a list is none of them: it is a switch for the whole list (RowOrder.vue).
export const FIELD_LOOKS = [
  { widget: 'radio', fits: isChoiceOf(1, MOST_ROUND), on: ['form'] },
  { widget: 'priority', fits: isChoiceOf(2, MOST_STARS), on: ALL },
  { widget: 'state_selection', fits: isOf('selection'), on: ALL },
  { widget: 'badge', fits: isOf('selection'), on: READ },
  { widget: 'statusbar', fits: isOf('selection', 'many2one'), on: ['top'], seen: true },
  { widget: 'percentpie', fits: isOf('integer', 'float'), on: ALL, seen: true },
  { widget: 'float_time', fits: isOf('float'), on: ALL },
  { widget: 'color_picker', fits: (field) => field.type === 'integer' && /color/u.test(field.name), on: ALL },
  { widget: 'many2one_avatar_user', fits: isOf('many2one'), on: READ },
  { widget: 'many2many_avatar_user', fits: (field) => isMany(field) && !field.file, on: READ },
  { widget: 'remaining_days', fits: isOf('date', 'datetime'), on: READ },
  { widget: 'avatar', fits: (field) => field.file === 'image', on: ['form'] },
].map((look) => ({ ...look, label: LOOKS[look.widget] }))

const USUAL = { widget: '', label: () => t('As usual') }
const gripLabel = () => t('A grip to drag the row by')

// Where a field of a screen stands, as `on` has it; '' where its look is not chosen: on a search, or beside the card of a board.
export function standsOn(arch, node) {
  const parent = parentsOf(arch).get(node)
  if (arch.tag === 'form') {
    return placeOf(arch, node)?.lines ? 'lines' : parent?.tag === 'header' || parent?.attrs.name === STEPS_ROW ? 'top' : 'form'
  }
  return arch.tag === 'list' || (arch.tag === 'kanban' && parent !== arch) ? arch.tag : ''
}

// The looks this field can be given there. `now`: the one it has, `shipped`: the one its app gives it, both '' for none. One the app chose
// that is not offered comes first, and stays until another is chosen. Steps in the bar at the top stay steps: any other field stands on
// the form itself.
export function looksFor(field, place, now, shipped) {
  const fitting = FIELD_LOOKS.filter((look) => look.on.includes(place) && look.fits(field))
  const offered = place === 'top' && now ? fitting : [USUAL, ...fitting]
  const isMissing = (widget) => widget && !offered.some((look) => look.widget === widget)
  return [
    ...(isMissing(shipped) ? [{ widget: shipped, label: () => t('As the app draws it'), own: true }] : []),
    ...(isMissing(now) && now !== shipped ? [{ widget: now, label: LOOKS[now] || gripLabel }] : []),
    ...offered,
  ]
}

const EXACTLY = [['second', t('With seconds')], ['minute', t('Without seconds')], ['hour', t('Without minutes')], ['day', t('The day alone')]]

// How exact a moment can be shown there: [[value, words]], `shipped` being what its app says; none where that is not chosen: for what is typed, and for days left.
export function exactnessFor(field, place, attrs, shipped) {
  const isRead = READ.includes(place) || (['form', 'lines'].includes(place) && (field.readonly || isAlways(attrs.readonly)))
  if (field.type !== 'datetime' || !isRead || ['remaining_days', 'next_activity'].includes(attrs.widget)) {
    return []
  }
  // What the app says in its options stays: what they leave out cannot come back.
  const usual = precisionOf({ options: attrs.options })
  return EXACTLY.filter(([value]) => value !== 'second' || usual === 'second' || shipped === 'second')
}
// What has to be set for a moment to be shown so: '' where it is without a word.
export const exactlyAs = (value, attrs, shipped) => (value === shipped ? shipped : value === precisionOf({ options: attrs.options }) ? '' : value)
