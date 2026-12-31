// Screens that ask the same thing again before the first answer is there: a board grouped anew, a form of rights typed in, a
// record read twice, a print station that is left. Only what was asked last shows.
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { ref } from 'vue'

import { loadComponent, moduleOf } from './component.js'
import { opened } from './drawing.js'
import { mountForm } from './form-screen.js'

const { untilGiven } = await import('../src/shared/in-turn.js')
const { parseXml } = await import('../src/views/xml.js')

const turns = async (count = 5) => {
  await new Promise((next) => {
    setTimeout(next, 1)
  })
  return count > 1 ? turns(count - 1) : null
}
let asked = []
const slow = (...args) =>
  new Promise((answer, refuse) => {
    asked.push({ args, answer, refuse })
  })
beforeEach(() => {
  asked = []
})

const boardStubs = {
  '../search/search.js': moduleOf('export const useSearch = () => ({ ...globalThis.__board.search, follow: (reload) => (globalThis.__board.reload = reload) })'),
  '../shared/store.js': moduleOf(`
    export const attempt = async (work) => { try { return await work() } catch (problem) { globalThis.__board.said.push(problem.message); return undefined } }
    export const currencyOf = () => null
    export const loadViews = (...args) => globalThis.__board.loadViews(...args)
    export const offerUndo = () => {}
    export const sure = async () => true`),
}

test('a board that is grouped anew asks for its columns with the model they came with, until the new ones are there', async () => {
  const link = (name) => ({ name, type: 'many2one', model: `${name}.model` })
  const grouping = ref(null)
  const rights = {}
  globalThis.__board = {
    said: [],
    search: { view: { order: '' }, grouping, domain: () => [], live: { ask: slow, begin() {}, state: { waiting: null, lit: new Set() } } },
    loadViews: (model) => new Promise((answer) => {
      rights[model] = (may) => answer({ may })
    }),
  }
  const KanbanView = await loadComponent(new URL('../src/boards/KanbanView.vue', import.meta.url), boardStubs)
  const screens = { fields: { name: { name: 'name', type: 'char' }, stage: link('stage'), team: link('team') }, kanban: parseXml('<kanban default_group_by="stage"><field name="name"/></kanban>'), may: { write: true } }
  const { got, close } = opened(KanbanView, { action: { id: 1, res_model: 'a.card', context: {} }, screens, trail: {}, crumbs: [] })
  const answerAll = async (action, answer) => {
    asked.filter((one) => one.args[1] === action).forEach((one) => one.answer(answer))
    asked = asked.filter((one) => one.args[1] !== action)
    await turns()
  }
  const shows = () => [got.data.ready, got.data.columns.map((column) => column.label), got.stages.value]
  await turns()
  await answerAll('read_group', { groups: [[[1, 'New'], 0]] })
  rights['stage.model']({ unlink: true })
  await turns()
  await answerAll('search', { records: [] })
  assert.deepEqual(shows(), [true, ['New'], { unlink: true }])
  grouping.value = { field: 'team', by: '' }
  assert.deepEqual(shows(), [true, ['New'], { unlink: true }])
  const sent = []
  const { api } = await import('../src/server/api.js')
  api.model = async (model, action, { ids, values }) => {
    sent.push([model, action, ids || values])
    return { id: 5 }
  }
  const [shown] = got.data.columns
  const type = (text) => {
    got.data.typed = text
  }
  got.startNaming(shown)
  type('Newer')
  await got.rename(shown)
  type('Later')
  await got.addColumn()
  assert.deepEqual([got.data.columns.map((column) => column.group.name), got.linked.value.model], [['stage', 'stage'], 'stage.model'])
  const unanswered = asked.length
  got.dropColumn(shown)
  await turns()
  assert.deepEqual(sent, [['stage.model', 'write', [1]], ['stage.model', 'create', { name: 'Later' }], ['stage.model', 'resequence', [1, 5]], ['stage.model', 'unlink', [1]]])
  assert.deepEqual(asked.at(unanswered).args[2].groupby, ['team'], 'the board is read again as it was chosen')
  asked = []
  globalThis.__board.reload()
  await answerAll('read_group', { groups: [[[7, 'Sales'], 0]] }) // and what may be done with teams is still being asked
  grouping.value = null
  globalThis.__board.reload()
  await answerAll('read_group', { groups: [[[1, 'New'], 0], [[2, 'Done'], 0]] })
  rights['stage.model']({ unlink: true })
  await turns()
  await answerAll('search', { records: [] })
  rights['team.model']({ unlink: false })
  await turns()
  await answerAll('search', { records: [] })
  assert.deepEqual(shows(), [true, ['New', 'Done'], { unlink: true }])
  grouping.value = { field: 'team', by: '' }
  globalThis.__board.reload()
  asked[0].refuse(new Error('no connection'))
  await turns()
  assert.deepEqual([globalThis.__board.said, got.group.value.name], [['no connection'], 'stage'])
  close()
})

const access = {
  fields: { name: { name: 'name', type: 'char', label: 'Name' } },
  form: parseXml('<form><field name="name"/></form>'),
  may: { create: true, write: true, unlink: true },
  actions: [],
  documents: [],
  printers: [],
  guardsAccess: true,
}

test('what an earlier change of somebody\'s rights would have taken is not said of the last one', async () => {
  const model = async (_model, action, ...rest) => {
    if (action === 'read') {
      return { records: [{ id: 1, name: 'as it was' }] }
    }
    return slow(action, ...rest)
  }
  const { app, state, form } = await mountForm({ model: 'res.role', recordId: 1, screens: access }, { model })
  const typed = async (name, checks) => {
    form.setValue('name', name)
    await untilGiven(() => turns(1).then(() => asked.length >= checks))
    assert.equal(asked.length, checks)
  }
  await typed('takes it', 1)
  await typed('takes nothing', 2)
  asked[1].answer({ warning: '' })
  await turns()
  asked[0].answer({ warning: 'You would lose Settings.' })
  await turns()
  assert.equal(state.accessNote, '')
  await typed('takes it again', 3)
  form.setValue('name', 'as it was') // nothing to save any more: nothing to be warned of
  await turns()
  asked[2].answer({ warning: 'You would lose Settings.' })
  await turns()
  assert.equal(state.accessNote, '')
  await typed('takes it', 4)
  asked[3].answer({ warning: 'You would lose Settings.' })
  await turns()
  assert.equal(state.accessNote, 'You would lose Settings.')
  app.unmount()
})

test('of two readings of a record the last one asked for shows, whichever answer comes first', async () => {
  let reading = async () => ({ records: [{ id: 1, name: 'as it was' }] })
  const { app, state, form } = await mountForm({ model: 'res.partner', recordId: 1, screens: { ...access, guardsAccess: false } }, { model: (...args) => reading(...args) })
  reading = slow
  const both = [state.discard(), state.discard()]
  asked[1].answer({ records: [{ id: 1, name: 'newest' }] })
  await both[1]
  assert.deepEqual([form.values.name, form.busy], ['newest', false])
  asked[0].answer({ records: [{ id: 1, name: 'older' }] })
  await both[0]
  assert.deepEqual([form.values.name, form.busy], ['newest', false])
  const again = [state.discard(), state.discard()]
  asked[2].answer({ records: [] })
  await again[0]
  assert.deepEqual([state.missing, form.busy], [false, true], 'nothing can be typed until the last one is there')
  asked[3].answer({ records: [{ id: 1, name: 'there' }] })
  await again[1]
  assert.deepEqual([form.values.name, form.busy], ['there', false])
  app.unmount()
})

test('a print station that is left prints nothing more, also when its printers were only being asked for', async () => {
  const work = { found: null, printed: 0 }
  globalThis.__station = {
    findPrinters: () => new Promise((answer) => {
      work.found = answer
    }),
    printNext: async () => {
      work.printed += 1
      return work.printed < 3 ? { id: work.printed, name: `paper ${work.printed}` } : null
    },
  }
  const PrintStation = await loadComponent(new URL('../src/documents/PrintStation.vue', import.meta.url), {
    './station.js': moduleOf('export const findPrinters = () => globalThis.__station.findPrinters(); export const newStationName = () => "one"; export const printNext = (...args) => globalThis.__station.printNext(...args)'),
  })
  const left = opened(PrintStation)
  left.close()
  work.found([{ id: 1, name: 'Desk' }])
  await turns()
  assert.equal(work.printed, 0)
  const { got, close } = opened(PrintStation)
  work.found([{ id: 1, name: 'Desk' }])
  await turns()
  assert.deepEqual([work.printed, got.printed.value.map((one) => one.name), got.busy.value, got.problem.value], [3, ['paper 2', 'paper 1'], false, ''])
  close()
})
