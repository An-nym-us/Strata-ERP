// Studio's side for automations: when a record is made or changed, ask something, then change a field, tell a colleague or send an
// email. It is tried as the person who works on it, with nothing kept; published, it works with their rights and no more.
import { computed, markRaw, reactive } from 'vue'

import { api, session } from '@client/server/api.js'
import { fieldsOf } from '@client/shared/exchange.js'
import { attempt, nameOf, notify, state } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { kindsIn } from '../dashboards/choices.js'
import { useDraft } from '../kit/draft.js'
import { same } from '../kit/written.js'
import FlowAdd from './FlowAdd.vue'
import FlowCanvas from './FlowCanvas.vue'
import FlowEdit from './FlowEdit.vue'
import FlowPicker from './FlowPicker.vue'
import FlowSettings from './FlowSettings.vue'
import { MOST_STEPS, changed, fits, moved, newStep, numberOf, pathOf, pathsIn, placeFor, placeOf, put, stepped, stepsIn, takeOut } from './flow-changes.js'
import { unsaidIn } from './flow-fields.js'
import { calledSo, lettersOf, sentences, triedWords } from './flow-words.js'
import { lightUp } from './lighting.js'

const NOTHING = { steps: [], settable: [], templates: [] }

export function side() {
  const call = (method, args = []) => api.call('studio.automation', [], method, args)
  const ask = async (method, args) => JSON.parse(await call(method, args))
  const draft = useDraft('studio.automation.version', () => !draft.published.number)
  let darken = () => {} // ends the lighting of the cards that is under way

  const board = reactive({
    draft,
    address: '',
    Canvas: markRaw(FlowCanvas),
    Picker: markRaw(FlowPicker),
    tabs: [
      { key: 'add', label: t('Add'), component: markRaw(FlowAdd) },
      { key: 'edit', label: t('Step'), component: markRaw(FlowEdit) },
      { key: 'settings', label: t('Automation'), component: markRaw(FlowSettings) },
    ],
    tab: 'add',
    devices: true,
    looking: false,
    picked: '', // the id of the step that is picked, or "start"
    asking: '', // what a window of the side's asks about: the 'record' to try it on, 'rules', or whether to 'remove' it
    question: computed(() => Boolean(board.asking)),
    all: [], // [{ id, name, model, on, published, owner, mine, there }]
    startable: [], // the models a new one can be about
    offer: NOTHING, // what this one can do: { steps, settable, templates }
    fields: {}, // of the models that were asked about, by their name: { model: { field: { ... } } }
    dragStep: null, // what a step is dragged with, as long as there is a canvas
    subject: null, // the record it is tried on, { id, name }
    trying: false,
    tried: null, // what the last try came to: { flow, told, path }
    lit: 0, // how many cards of its path are lit by now
    flow: computed(() => draft.content),
    record: computed(() => board.all.find((one) => String(one.id) === board.address) || null),
    step: computed(() => (board.picked && draft.content && placeOf(draft.content, board.picked)?.step) || null),
    model: computed(() => draft.content?.start.model || ''),
    own: computed(() => board.fields[board.model] || {}), // the fields of the records it is about
    title: computed(() => (board.address ? board.record?.name || t('Automation') : '')),
    subtitle: computed(() => (board.address ? board.record?.published ? board.record.on ? t('Switched on') : t('Switched off') : t('Not published yet') : '')),
    kinds: computed(() => kindsIn(state.menus).filter((one) => board.startable.includes(one.model))),
    // What things are called (flow-words.js).
    names: computed(() => ({ records: board.recordsName(board.model), field: board.fieldAt, person: (id, model) => nameOf(model, id), template: (id) => board.offer.templates.find((one) => one.id === id)?.name || t('an email that is not there') })),
    // The last try, as long as the automation is the one that was tried.
    result: computed(() => (board.tried && draft.content && same(board.tried.flow, draft.content) ? board.tried : null)),
    triedLines: computed(() => (board.result ? triedWords(board.result.flow, board.result.told, board.result.path, board.names).slice(0, board.lit) : [])),
    letters: computed(() => (board.result ? lettersOf(board.result.told) : [])), // what would have been said

    recordsName: (model) => kindsIn(state.menus).find((one) => one.model === model)?.label || t('Records'),
    // A field of the record, "email", or of one it links to, "partner_id.email"; null where there is none.
    fieldAt(path) {
      const [first, further] = path.split('.')
      const field = board.own[first] || null
      const below = (further && field && board.fields[field.model]?.[further]) || null
      if (further) {
        return below && { ...below, label: `${field.label}: ${below.label}` }
      }
      return field
    },
    // Asks what fields a model has, once; nothing where the person may not see such records.
    async reach(model) {
      if (model && !board.fields[model]) {
        const all = await fieldsOf(model).catch(() => [])
        Object.assign(board.fields, { [model]: Object.fromEntries(all.map((field) => [field.name, field])) })
      }
    },
    reachPaths: () => Promise.all(pathsIn(draft.content).map((path) => board.reach(board.own[path.split('.')[0]]?.model))),

    async open(address) {
      board.forget()
      Object.assign(board, { address: '', picked: '', asking: '', subject: null, offer: NOTHING })
      const [, offer] = await Promise.all([draft.open(Number(address)), ask('steps_for_automation', [Number(address)]), board.learn()])
      await board.reach(draft.content.start.model)
      Object.assign(board, { address, offer, picked: 'start', tab: draft.content.steps.length ? 'edit' : 'add' })
      await board.reachPaths()
    },
    async learn() {
      const [all, startable] = await Promise.all([ask('own_automations'), ask('models_for_automations')])
      Object.assign(board, { all, startable })
    },
    make: async (name, model) => String(await call('make_automation', [name, model])),

    // ---- the steps ----

    pick(id) {
      board.picked = id
      board.tab = id ? 'edit' : board.tab
    },
    // The next card up or down; false where there is none.
    pickBeside(isDown) {
      const ids = ['start', ...stepsIn(draft.content.steps).map(({ step }) => step.id)]
      const next = ids[ids.indexOf(board.picked) + (isDown ? 1 : -1)]
      if (next) {
        board.pick(next)
      }
      return Boolean(next)
    },
    // Whether a step, or a new one of a kind, can stand at a place.
    canStand: (dragged, place) => (dragged.id ? moved(draft.content, dragged.id, place) !== null : fits(draft.content, newStep(dragged.kind), place)),
    add(kind, place = null) {
      const step = newStep(kind)
      const where = place || placeFor(draft.content, step, board.picked)
      const next = where && put(draft.content, step, where)
      if (next) {
        board.become(next)
        board.pick(step.id)
      } else {
        notify(stepsIn(draft.content.steps).length >= MOST_STEPS ? t('An automation has at most {0} steps.', MOST_STEPS) : t('There is no room for it here. Pick the step it should stand behind.'))
      }
    },
    move(id, place) {
      board.become(moved(draft.content, id, place))
      board.pick(id)
    },
    // One place up or down; false where there is none.
    shift(isDown) {
      const next = board.step && stepped(draft.content, board.picked, isDown)
      board.become(next)
      return Boolean(next)
    },
    become(next, key = '') {
      if (next && next !== draft.content) {
        board.forget()
        draft.change(next, key)
        attempt(board.reachPaths)
      }
    },
    say: (more, key = '') => board.become(changed(draft.content, board.picked, more), key && `${key} ${board.picked}`),
    sayStart: (more) => board.become({ ...draft.content, start: { ...draft.content.start, ...more } }),
    takeOff() {
      const { picked } = board
      const before = stepsIn(draft.content.steps).findIndex(({ step }) => step.id === picked) - 1
      board.picked = stepsIn(draft.content.steps)[before]?.step.id || 'start'
      board.become(takeOut(draft.content, picked))
    },

    // Where something was not said that has to be, picks the first such step and asks for it; whether there is one.
    askUnsaid() {
      const [first] = unsaidIn(draft.content)
      if (first) {
        board.pick(first.id)
        notify(t('Step {0}: say what {1} becomes.', numberOf(draft.content, first.id), board.fieldAt(first.name)?.label || t('a field that is not there')))
      }
      return Boolean(first)
    },

    // ---- trying it ----

    // Goes through it for a record as the person themselves. The server takes back whatever it does.
    async tryOn(subject = board.subject) {
      if (board.trying || !subject) {
        return
      }
      board.forget()
      Object.assign(board, { subject, trying: true })
      const { thing, content } = draft
      const told = await attempt(() => ask('try_automation', [thing, JSON.stringify(content), subject.id]))
      Object.assign(board, { trying: false })
      if (told && draft.thing === thing) {
        Object.assign(board, { tried: { flow: content, told, path: pathOf(content, told) } })
        darken = lightUp(board.tried.path.length, (count) => (board.lit = count))
      }
    },
    // Where a card is on the path that was tried: "" while it is not, 'waits' until its turn, 'past' where it did not come by,
    // or what came of it (pathOf).
    stateOf(id) {
      if (!board.result) {
        return ''
      }
      const at = board.result.path.findIndex((one) => one.id === id)
      const isOver = board.lit >= board.result.path.length
      return at < 0 ? (isOver ? 'past' : 'waits') : at < board.lit ? board.result.path[at].how : 'waits'
    },
    // All cards are as usual again.
    forget() {
      darken()
      Object.assign(board, { tried: null, lit: 0 })
    },

    // ---- the automation itself ----

    async rename(name) {
      await call('rename_automation', [draft.thing, name])
      await board.learn()
    },
    async turn(isOn) {
      await call('switch_automation', [draft.thing, isOn])
      await board.learn()
    },
    // Deletes it for good; its name was typed.
    async remove(typed) {
      await draft.keep()
      if (draft.waiting) {
        throw new Error(t('Your last changes could not be kept, so this stays open. Undo them, or try again in a moment.'))
      }
      await call('remove_automation', [draft.thing, typed])
      Object.assign(board, { address: '', picked: '', asking: '' })
      location.hash = '#/automations'
    },
    sentences: () => sentences(draft.published.content, draft.content, board.names, { isNew: !draft.published.number, name: board.title }),
    whenSeen() {
      const { record } = board
      const rights = t('It works with your rights, {0}: it can do what you may, and no more.', session.user?.name || '')
      return [rights, record?.published && !record.mine && record.owner ? t('Until now it worked with the rights of {0}.', record.owner) : '', record?.published && !record.on ? t('It stays switched off until you switch it on.') : ''].filter(Boolean).join(' ')
    },
    async published() {
      await board.learn()
      return board.record?.on ? t('Published. It works from now on.') : t('Published. It is still switched off.')
    },
    calledSo: (step) => `${numberOf(draft.content, step.id)}. ${calledSo(step, board.names)}`,
    key(event) {
      const way = { ArrowUp: 'up', ArrowDown: 'down' }[event.key]
      if (way) {
        return event.altKey ? board.shift(way === 'down') : board.pickBeside(way === 'down')
      }
      if (event.key === 'Escape' && (board.picked || board.tried)) {
        board.forget()
        board.picked = ''
        return true
      }
      if ((event.key === 'Delete' || event.key === 'Backspace') && board.step) {
        board.takeOff()
        return true
      }
      return false
    },
  })
  // Nothing that was forgotten is published: it is asked for, before the server refuses it in words that name no field.
  const { publish } = draft
  draft.publish = async (...how) => !board.askUnsaid() && publish(...how)
  return board
}
