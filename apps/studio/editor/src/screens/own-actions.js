// Studio's own entries in the menu "Actions" of the records a screen shows (OwnActions.h on the server): what stands in them, and the
// side they are worked on, which is a draft beside that of the screen, as they are for every screen of these records.
import { computed, reactive, watch } from 'vue'

import { api } from '@client/server/api.js'
import { fieldsOf } from '@client/shared/exchange.js'
import { attempt, sure, viewsChanged } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { isUnsaid } from '../flows/flow-fields.js'
import { useDraft } from '../kit/draft.js'
import { copy, same } from '../kit/written.js'
import { newName } from './changes.js'

export const MOST_ACTIONS = 20 // as the server has them
export const MOST_SET = 5
export const PLACES = [['list', t('In lists')], ['form', t('On the form')]]
const EVERYWHERE = PLACES.map(([place]) => place)

export const placesOf = (action) => action.on || EVERYWHERE
// The same with a place more or less; with none it would be nowhere, so the other one takes its place.
export function withPlace(action, place, isOn) {
  const on = EVERYWHERE.filter((one) => (one === place ? isOn : placesOf(action).includes(one)))
  return on.length ? on : EVERYWHERE.filter((one) => one !== place)
}
// Without what says the same as nothing: no roles, and both places.
function tidy(action) {
  const { roles = [], on = EVERYWHERE, ...rest } = action
  return { ...rest, ...(roles.length ? { roles } : {}), ...(on.length < EVERYWHERE.length ? { on } : {}) }
}

const called = (action) => action.label.trim()
// Whether the server would take it: people see a name no other one has, and every field it sets has a value.
export const isWhole = (action, all) => Boolean(called(action)) && action.set.length > 0 && !action.set.some((one) => isUnsaid(one.value)) && !all.some((one) => one !== action && called(one) === called(action))

// What is another one than it was, in words. `roleName`: what the role with this key is called.
export function saidOfActions(before, after, roleName) {
  const gone = before.filter((was) => !after.some((one) => one.name === was.name)).map((was) => t('"{0}" is taken out of the menu Actions', was.label))
  const told = after.flatMap((one) => {
    const was = before.find((other) => other.name === one.name)
    if (!was) {
      return [t('"{0}" is new in the menu Actions', one.label)]
    }
    const places = placesOf(one)
    return [
      was.label === one.label ? '' : t('"{0}" is called "{1}"', was.label, one.label),
      same(was.set, one.set) ? '' : t('"{0}" sets something else', one.label),
      same(was.roles || [], one.roles || []) ? '' : one.roles ? t('"{0}" is seen only by: {1}', one.label, one.roles.map(roleName).join(', ')) : t('"{0}" is there for everybody again', one.label),
      same(placesOf(was), places) ? '' : t('"{0}" is offered here: {1}', one.label, PLACES.filter(([place]) => places.includes(place)).map(([, words]) => words).join(', ')),
    ]
  })
  const isMoved = !same(before.filter((was) => after.some((one) => one.name === was.name)).map((one) => one.name), after.filter((one) => before.some((was) => was.name === one.name)).map((one) => one.name))
  return [...gone, ...told, isMoved ? t('The actions stand in another order') : ''].filter(Boolean)
}

// `screen`: the side for screens. What is not whole yet stands in `entries` alone: the draft has the last that was.
export function actionsOf(screen) {
  const draft = useDraft('studio.action.version')
  const board = reactive({
    draft,
    isThere: false, // whether actions can be made for these records, and what there is was read
    own: {}, // the fields of the records, by their names
    offer: { settable: [] },
    entries: [],
    picked: '', // the name of the one that is open
    entry: computed(() => board.entries.find((one) => one.name === board.picked) || null),
    // The open one as the panel of an automation has a step that sets fields (flows/field-values.js).
    step: computed(() => ({ fields: (board.entry?.set || []).map(({ field, value }) => ({ name: field, value })) })),
    unfinished: computed(() => board.entries.filter((one) => !isWhole(one, board.entries))),

    // Where it cannot be learnt whether there can be any, there is nothing to arrange.
    async learn() {
      const told = await api.call('studio.action', [], 'actions_for', [screen.model]).then(JSON.parse, () => null)
      if (!told?.id) {
        return
      }
      await attempt(async () => {
        const [all] = await Promise.all([fieldsOf(screen.model), draft.open(told.id)])
        Object.assign(board, { own: Object.fromEntries(all.map((field) => [field.name, field])), offer: told, isThere: true })
      })
    },
    become(entries, key = '') {
      board.entries = entries
      if (!board.unfinished.length && !same(entries, draft.content)) {
        draft.change(entries, key)
      }
    },
    change: (more, key = '') => board.become(board.entries.map((one) => (one.name === board.picked ? tidy({ ...one, ...more }) : one)), key && `${key} ${board.picked}`),
    say: ({ fields }, key = '') => board.change({ set: fields.map(({ name, value }) => ({ field: name, value })) }, key),
    add() {
      const made = { name: newName().replace('_', '_a'), label: '', set: [] }
      board.become([...board.entries, made])
      board.picked = made.name
    },
    takeAway() {
      const { picked } = board
      board.picked = ''
      board.become(board.entries.filter((one) => one.name !== picked))
    },
    // What is not whole is not kept: back to what the draft has.
    forget() {
      board.entries = copy(draft.content)
    },
    undo() {
      if (board.unfinished.length) {
        board.forget()
      } else {
        draft.undo()
      }
    },
    // Whether the window can be closed: what is not whole goes then, when they say so.
    async leave() {
      const [first] = board.unfinished
      if (first && !(await sure(t('Close it all the same? "{0}" is not finished, and what you did last is gone then.', called(first) || t('New action')), t('Close it'), true))) {
        return false
      }
      board.forget()
      await draft.keep()
      return true
    },

    // ---- for the windows to publish in and of the history ----
    sentences: () => saidOfActions(draft.published.content, draft.content, screen.roleName),
    whenSeen: () => t('Holds for all screens of these records.'),
    async published() {
      viewsChanged() // the client keeps which actions there are
      return t('Published. The menu Actions has it from now on.')
    },
  })
  watch(
    () => draft.content,
    (content) => {
      if (content && !same(content, board.entries)) {
        board.entries = copy(content)
      }
    },
  )
  return board
}
