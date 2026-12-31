// What a draft of a dashboard changes, for "Review and publish".
import { t } from '@client/shared/texts.js'
import { same } from '../kit/written.js'
import { calledSo } from './choices.js'
import { kindOfFilter } from './chosen.js'

const PLACE = ['col', 'span', 'row', 'rows']

// What a tile says of what it shows, in words.
const PARTS = [[['text'], t('its words')], [['model'], t('what it is about')], [['measure', 'values', 'how'], t('what is counted')], [['first', 'second', 'number'], t('what it is worked out from')], [['drawn'], t('how it is drawn')], [['by', 'part'], t('what the bars stand for')], [['across', 'across_part'], t('what its columns stand for')], [['then_by'], t('its colours')], [['tone'], t('its colour')], [['fields'], t('its columns')], [['order', 'sort', 'down'], t('its order')], [['most'], t('how many lines it has')], [['rules', 'period', 'date'], t('which records it is about')], [['against'], t('what it is compared with')], [['goal', 'less'], t('its goal')], [['follows'], t('what it follows')]]
// What one kind calls otherwise.
const OWN_PARTS = { table: [[['by', 'part'], t('what its lines stand for')]], sum: [[['first', 'how', 'second', 'number'], t('what it is worked out from')]] }
function partsOf(tile) {
  const own = OWN_PARTS[tile.type] || []
  const isOwn = (key) => own.some(([keys]) => keys.includes(key))
  return [...own, ...PARTS.filter(([keys]) => !keys.some(isOwn))]
}
// Which of these `parts`, [[keys, words], ...], are others in `now` than in `was`: their words.
export const whatChanged = (was, now, parts) => parts.filter(([keys]) => keys.some((key) => !same(was[key], now[key]))).map(([, words]) => words)

const filterName = (filter) => (filter.label || '').trim() || kindOfFilter(filter).label
// What of it readers can choose now, and what they could before.
function filterSentences(was, now) {
  const idsOf = (filters) => filters.map((filter) => filter.id)
  const before = new Map(was.map((filter) => [filter.id, filter]))
  return [
    ...now.filter((filter) => !before.has(filter.id)).map((filter) => t('Readers can choose "{0}"', filterName(filter))),
    ...was.filter((filter) => !idsOf(now).includes(filter.id)).map((filter) => t('Readers cannot choose "{0}" any more', filterName(filter))),
    ...now.filter((filter) => before.has(filter.id) && !same(before.get(filter.id), filter)).map((filter) => t('What readers can choose as "{0}" is called or begins otherwise', filterName(filter))),
  ]
}

// What of it says where it stands, and what of that says beside what.
const WHERE = ['place', 'under']
const ORDER = ['after', 'first']
const differsIn = (keys, was, now) => keys.some((key) => !same(was[key] || '', now[key] || ''))

// "in the menu of Sales, under Orders, after Quotations". That it stands at the end is said where it stood elsewhere there before.
function whereIn(was, now, { placeName, standing }) {
  const { group, neighbour, isThere } = now.place || now.after ? standing(now) : { isThere: true }
  const isMoved = !differsIn(WHERE, was, now) && differsIn(ORDER, was, now)
  const order = now.first ? t('at the beginning') : neighbour ? t('after {0}', neighbour.name) : now.after || isMoved ? t('at the end') : ''
  const inApp = isThere ? [group && t('under {0}', group.name), order] : [now.under && t('in a part that is not there')]
  return [now.place === '' ? t('on the home screen') : t('in the menu of {0}', placeName(now.place)), ...inApp].filter(Boolean).join(', ')
}

// `was` and `now`: contents; `placeName(place)` and `roleName(key)` give the words for them, and `standing(content)` what there is of the
// group and the neighbour it names (standing.js); `isNew`: nobody has seen it yet.
export function sentences(was, now, { placeName, standing, roleName, isNew }) {
  const forWhom = (roles) => (roles?.length ? t('only for {0}', roles.map(roleName).join(', ')) : t('for everybody'))
  const where = whereIn(was, now, { placeName, standing })
  // A tile is not said to follow otherwise where all that happened is that the filter came or went.
  const kept = (was.filters || []).map((filter) => filter.id).filter((id) => (now.filters || []).some((filter) => filter.id === id))
  const heeding = (tile) => ({ ...tile, follows: (tile.follows || []).filter((line) => kept.includes(line.filter)) })
  const before = new Map(was.items.map((tile) => [tile.id, tile]))
  const stays = now.items.filter((tile) => before.has(tile.id)).map((tile) => [before.get(tile.id), tile])
  const added = now.items.filter((tile) => !before.has(tile.id))
  const gone = was.items.filter((tile) => !now.items.some((one) => one.id === tile.id))
  return [
    ...(isNew ? [`${t('The dashboard "{0}" appears {1}', now.name, where)}, ${forWhom(now.roles)}`] : []),
    ...(!isNew && was.name !== now.name ? [t('It is called "{0}"', now.name)] : []),
    ...(!isNew && differsIn([...WHERE, ...ORDER], was, now) ? [t('It stands {0}', where)] : []),
    ...(!isNew && !same(was.roles, now.roles) ? [t('It is {0}', forWhom(now.roles))] : []),
    ...filterSentences(was.filters || [], now.filters || []),
    ...added.map((tile) => t('"{0}" added', calledSo(tile))),
    ...gone.map((tile) => t('"{0}" taken off', calledSo(tile))),
    ...stays.filter(([old, tile]) => (old.title || '') !== (tile.title || '')).map(([old, tile]) => (tile.title ? t('"{0}" is called "{1}"', calledSo(old), tile.title) : t('"{0}" has no title any more', calledSo(old)))),
    ...stays.map(([old, tile]) => [tile, whatChanged(heeding(old), heeding(tile), partsOf(tile))]).filter(([, parts]) => parts.length).map(([tile, parts]) => t('"{0}" changed: {1}', calledSo(tile), parts.join(', '))),
    ...stays.filter(([old, tile]) => PLACE.some((key) => old[key] !== tile[key])).map(([, tile]) => t('"{0}" moved or resized', calledSo(tile))),
    ...[...added.filter((tile) => tile.roles?.length), ...stays.filter(([old, tile]) => !same(old.roles || [], tile.roles || [])).map(([, tile]) => tile)].map((tile) => t('"{0}" is {1}', calledSo(tile), forWhom(tile.roles))),
  ]
}
