// Who needs what a person is about to take from a screen, in words: the server finds it (Needs.h) for the changes as a whole,
// and what one change is asked about is what was not there before it.
import { debugMode } from '@client/debug/debug-mode.js'
import { titleOf } from '@client/settings/apps.js'
import { t } from '@client/shared/texts.js'
import { walk } from '@client/views/xml.js'
import { written } from '../kit/written.js'
import { hiddenBy } from './changes.js'
import { nodeAt } from './places.js'

// Those that stop publishing first.
const inOrder = (needs) => [...needs.filter((need) => need.stops), ...needs.filter((need) => !need.stops)]

export function newNeeds(now, before) {
  const known = new Set(before.map(written))
  return inOrder(now.filter((need) => !known.has(written(need))))
}
// What is said when all is published: what stops it whether it is new or not, and of the rest what is not published yet.
export const needsToSay = (now, published) => inOrder([...now.filter((need) => need.stops), ...newNeeds(now, published).filter((need) => !need.stops)])

// A field of lines is written "order_line/name".
function labelOf(screen, path, own = '') {
  const [name, ...inside] = path.split('/')
  const outer = screen.fields[name]?.label || titleOf(name)
  const inLines = inside.length === 1 && screen.fieldsAt?.({ lines: name })[inside[0]]?.label
  return inside.length ? t('{0} in {1}', own || inLines || titleOf(inside.at(-1)), outer) : own || outer
}
// What the apps call a field on this screen, each time it stands there. `screen`: what the words are taken from, { kind, fields, shipped }.
const shippedLabels = (screen, name) => {
  const nodes = walk(screen.shipped, ['field']).filter((node) => node.tag === 'field' && node.attrs.name === name) // not those of its lines
  return nodes.length ? nodes.map((node) => node.attrs.string || labelOf(screen, name)) : [labelOf(screen, name)]
}

// What the server cannot know, as it has no labels: of the other screens those count that call a field what this one called it.
export const isWorthSaying = (need, screen) => need.why !== 'called' || shippedLabels(screen, need.field).includes(need.label || labelOf(screen, need.field))

// What is seen here without asking: the total under a column goes with the column. `changes`: as homes.
export const totalsLost = (screen, changes) =>
  (screen.kind === 'list'
    ? hiddenBy(changes)
        .filter((home) => !home.added && nodeAt(screen.shipped, home)?.attrs.sum)
        .map((home) => ({ why: 'summed', field: home.name, app: '', stops: false }))
    : [])

const KINDS = { form: () => t('The form'), list: () => t('The list'), kanban: () => t('The board'), graph: () => t('The chart'), pivot: () => t('The pivot table'), calendar: () => t('The calendar'), gantt: () => t('The timeline'), activity: () => t('The list of activities'), search: () => t('The search'), document: () => t('The printed page') }
// Another screen as people know it: 'The board', 'The form "Contact"'. Its technical name is said in debug mode alone.
const calledScreen = ({ kind, title, view }) => `${KINDS[kind] ? KINDS[kind]() : t('Another screen')}${title ? ` "${title}"` : ''}${debugMode.on ? ` (${view})` : ''}`

// One need as a person reads it: { key, app, icon: a sign where no app needs it, words, stops }.
export function needLine(need, screen) {
  const app = need.app ? titleOf(need.app) : t('A screen made in Settings')
  const called = need.field ? labelOf(screen, need.field, need.label) : ''
  const things = (need.fields || []).map((name) => labelOf(screen, name)).join(', ')
  const [roles, hiddenFrom] = [need.roles, need.not_roles].map((names) => (names || []).join(', '))
  // Who cannot fill it in any more: those without the roles it is kept to, and those with the roles it is hidden from.
  const both = (without, having) => [...(roles || !hiddenFrom ? [without()] : []), ...(hiddenFrom ? [having()] : [])].join(' ')
  const said = {
    required: () => (need.stops ? t('Nothing new can be saved here without "{0}": it always has to be filled in.', called) : both(
      () => t('People without the role {0} cannot save anything new here, because "{1}" always has to be filled in.', roles, called),
      () => t('People with the role {0} cannot save anything new here, because "{1}" always has to be filled in.', hiddenFrom, called),
    )),
    asked_for: () => both(
      () => (roles ? t('People without the role {0} cannot fill in "{1}" any more. The app asks for it here, and may refuse to save something new without it.', roles, called) : t('The app asks for "{0}" here, always or in some cases. Without it, it may refuse to save anything new.', called)),
      () => t('People with the role {0} cannot fill in "{1}" any more. The app asks for it here, and may refuse to save something new without it.', hiddenFrom, called),
    ),
    // Hidden, only to read or switched off by people: one sentence that is true of each.
    sometimes: () => t('"{0}" always has to be filled in, and now people cannot always do that. Where they cannot, nothing new can be saved.', called),
    not_a_column: () => t('"{0}" always has to be filled in, but not in the rows here. New ones cannot be saved from them.', called),
    hangs_on: () => (things ? t('{0} has something of its own here ({1}), and it would lose its place.', app, things) : t('{0} changes something here, and that would lose its place.', app)),
    made_of: () => (things ? t('{0} is made out of this one. What {1} has there ({2}) would lose its place.', calledScreen(need.screen), app, things) : t('{0} is made out of this one. What {1} changes there would lose its place.', calledScreen(need.screen), app)),
    called: () => t('{0} still calls it "{1}".', calledScreen(need.screen), called),
    summed: () => t('The total under "{0}" goes with it.', called),
    said: () => need.what,
  }
  return { key: written(need), app, ...(need.app ? {} : { icon: need.why === 'summed' ? 'number' : 'form' }), words: said[need.why](), stops: need.stops }
}

// The needs as lines, those that say the same to a person once: two boards without a title are "the board" both.
export const needLines = (needs, screen) => needs.map((need) => needLine(need, screen)).filter((line, at, all) => all.findIndex((one) => one.app === line.app && one.words === line.words) === at)
