// Unit tests of a board's card dragging: a within-column move is kept only where the model
// keeps its order, cards still move between columns without it, and a move nothing saved
// is put back in the order the server has.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'
import { h, inject } from 'vue'
import { createApp } from './drawing.js'
import { loadComponent, moduleOf, sourceOf } from './component.js'
import { inTurn } from '../src/shared/in-turn.js'
import { waitUntil } from './waiting.js'
Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { parseXml } = await import('../src/views/xml.js')
const componentFile = new URL('../src/boards/KanbanView.vue', import.meta.url)

const stubs = {
  '../search/search.js': moduleOf('export function useSearch() { return globalThis.__board.search }'),
  '../shared/store.js': moduleOf(`
    export async function attempt(work) {
      try { return await work() } catch (problem) { globalThis.__board.errors.push(problem); return undefined }
    }
    export function currencyOf() { return null }
    export function loadViews() { return Promise.resolve({ may: {} }) }
    export function offerUndo(text, undo) { globalThis.__board.undos.push({ text, undo }) }
    export function sure() { return Promise.resolve(true) }
  `),
  '../server/api.js': moduleOf('export const api = { model: (...args) => globalThis.__board.model(...args) }'),
  '../shared/drag.js': moduleOf('export function dragFrom(event, handlers) { globalThis.__board.drag = handlers }'),
  '../shared/texts.js': moduleOf('export function t(text) { return text }'),
  '../shared/actions.js': moduleOf('export function followAction(next, how) { globalThis.__board.followed.push(next); return how.reload() }'),
}

const KanbanView = await loadComponent(componentFile, stubs)


let boards = 0

// A board of two columns with a server that remembers the records and their order in each. `more`: values every card has besides,
// a list of links or a text. `server.stageRules`: what the server changes by itself in a record whose stage changes.
// `folded`: the stages that say their column starts folded.
async function openBoard({ many = 0, folded = [], sequenced = false, order = '', draggable = true, grouped = true, refuse = false, clash = false, more = {}, may: rights = { create: true, write: true, unlink: true } } = {}) {
  const fields = {
    name: { name: 'name', type: 'char' },
    stage_id: { name: 'stage_id', type: 'many2one', model: 'board.stage' },
  }
  for (const [name, value] of Object.entries(more)) {
    fields[name] = { name, type: Array.isArray(value) ? 'many2many' : 'char' }
  }
  if (sequenced) {
    fields.sequence = { name: 'sequence', type: 'integer', readonly: false }
  }
  const records = new Map([['One', 1], ['Two', 1], ['Three', 1], ['Four', 2]].map(([name, stage], at) => [at + 1, { id: at + 1, name, stage_id: stage, ...(sequenced ? { sequence: 10 * (at + 1) } : {}) }]))
  records.forEach((record) => Object.assign(record, structuredClone(more)))
  const columns = { 1: [1, 2, 3], 2: [4] }
  for (let id = 3; id <= many; id += 1) {
    columns[id] = [100 + id]
    records.set(100 + id, { id: 100 + id, name: `Card ${id}`, stage_id: id })
  }
  const calls = []
  const asked = []
  const stageRules = []
  const place = (id, stage) => {
    for (const [key, ids] of Object.entries(columns)) {
      if (key !== String(stage)) {
        columns[key] = ids.filter((one) => one !== id)
      }
    }
    if (!columns[String(stage)].includes(id)) {
      columns[String(stage)].push(id)
    }
  }
  const setValues = (id, values) => {
    const record = records.get(id)
    for (const [name, value] of Object.entries(values)) {
      if (Array.isArray(value)) { // [4, id] links, [3, id] takes a link away
        value.forEach(([what, one]) => (record[name] = [...record[name].filter((other) => other !== one), ...(what === 4 ? [one] : [])]))
      } else {
        record[name] = value
      }
    }
    if (Object.hasOwn(values, 'stage_id')) {
      place(id, values.stage_id)
      stageRules.forEach((rule) => rule(record))
    }
  }
  const ask = async (model, action, body) => {
    asked.push({ action, body })
    if (action === 'read_group') {
      const groups = Object.keys(columns).map((key) => [[Number(key), key === '1' ? 'New' : 'Done'], columns[key].length])
      return { groups: groups.slice(0, body.limit), folded, ...(groups.length > body.limit ? { more: true } : {}) }
    }
    if (action === 'search') {
      const term = (body.domain || []).find((one) => Array.isArray(one) && one[0] === 'stage_id')
      const ids = term ? columns[String(term[2])] : Object.values(columns).flat()
      const start = body.offset || 0
      const rows = ids.slice(start, start + (body.limit || ids.length)).map((id) => ({ ...records.get(id) }))
      return { records: rows }
    }
    if (action === 'count') {
      return { count: records.size }
    }
    throw new Error(`the board asked for an unexpected ${action}`)
  }
  let clashLeft = clash
  const server = { calls, asked, records, columns, stageRules, clash: () => (clashLeft = true) }
  const cameMeanwhile = (id) => {
    if (!clashLeft) {
      return null
    }
    clashLeft = false
    records.get(id).name = 'Theirs'
    return Object.assign(new Error('Somebody else saved this record since it was shown here.'), {
      status: 409,
      kind: 'ChangedMeanwhile',
      details: { theirs: { stage_id: records.get(id).stage_id }, by: { id: 2, name: 'Ada' } },
    })
  }
  const model = async (name, action, body) => {
    calls.push({ action, body })
    if (action.startsWith('call/')) {
      return { result: globalThis.__board.answer }
    }
    if (action === 'write') {
      if (refuse) {
        throw new Error('Access denied')
      }
      const clashProblem = cameMeanwhile(body.ids[0])
      if (clashProblem) {
        throw clashProblem
      }
      for (const id of body.ids) {
        setValues(id, body.values)
      }
      return { ok: true }
    }
    if (action === 'resequence') {
      const moved = body.moved || {}
      const clashProblem = moved.id === undefined ? null : cameMeanwhile(moved.id)
      if (clashProblem) {
        throw clashProblem
      }
      if (moved.id !== undefined && moved.values) {
        setValues(moved.id, moved.values)
      }
      if (body.ids && body.ids.length) {
        const target = moved.id === undefined ? Object.keys(columns).find((key) => body.ids.every((id) => columns[key].includes(id))) : String(records.get(moved.id).stage_id)
        if (target !== undefined) {
          columns[target] = [...body.ids]
          body.ids.forEach((id, at) => (records.get(id).sequence = at + 1))
        }
      }
      return { ok: true }
    }
    if (action === 'read') {
      return { records: body.ids.map((id) => ({ ...records.get(id) })) }
    }
    throw new Error(`the board sent an unexpected ${action}`)
  }
  // Calls in one transaction, as src/server/api.js sends them. The two readings around the change are not noted in `calls`.
  globalThis.fetch = async (path, { body }) => {
    assert.match(path, /\/rpc\/atomic$/u)
    const answers = []
    let failed = null
    await inTurn(JSON.parse(body), async ({ id, method, params }) => {
      const action = method.split('.').at(-1)
      try {
        const result = failed ? null : action === 'search' ? { records: params.domain[0][2].map((one) => structuredClone(Object.fromEntries(['id', ...params.fields].map((name) => [name, records.get(one)[name]])))) } : await model('board.card', action, params)
        answers.push(failed ? { id, error: { code: -32002, message: 'not run' } } : { id, result })
      } catch (problem) {
        failed = problem
        answers.push({ id, error: { code: problem.kind === 'ChangedMeanwhile' ? -32001 : -32602, message: problem.message } })
      }
    })
    return { ok: true, status: 200, json: async () => (failed ? answers.map((one) => (one.error ? one : { id: one.id, error: { code: -32002, message: 'not kept' } })) : answers) }
  }
  const board = {
    search: {
      follow(again) {
        board.again = again // reads the board again: quietly as it stands, or for another search
      },
      live: { ask, begin: () => {}, state: { lit: new Set() } },
      grouping: { value: '' },
      view: { order },
      domain: () => [],
      open: async () => {},
      openNew: () => {},
      openFrom: async () => {},
      opening: (id, reload) => ({ id, reload }),
    },
    model,
    errors: [],
    followed: [],
    answer: null,
    undos: [],
    drag: null,
  }
  globalThis.__board = board
  globalThis.window = { addEventListener() {}, removeEventListener() {} }
  const screens = {
    fields,
    kanban: parseXml(`<kanban${grouped ? ' default_group_by="stage_id"' : ''}${draggable ? '' : ' records_draggable="0"'}><field name="name"/><field name="stage_id"/>${Object.keys(more).map((name) => `<field name="${name}"/>`).join('')}</kanban>`),
    may: rights,
  }
  boards += 1
  const action = { id: boards, active: 1, res_model: 'board.card', context: {}, names: {} }
  const app = createApp({ ...KanbanView, render: () => h({ setup() {
    board.given = inject('board')
    return () => null
  } }) }, { action, screens, trail: {}, kind: 'kanban', crumbs: [] })
  app.mount({})
  const state = app._instance.setupState
  await waitUntil(() => state.data.ready && state.data.columns.length > 0 && state.data.columns.every((column) => !column.loading), 'the board to be loaded')
  return { app, state, board, server }
}

async function withBoard(options, run) {
  const opened = await openBoard(options)
  try {
    await run(opened)
  } finally {
    opened.app.unmount()
  }
}

const idsIn = (column) => column.records.map((record) => record.id)
const press = () => ({ target: { closest: () => null }, currentTarget: {} })

// What the template gives a column's cards: offsets of the cards that are not lifted, and the
// column element the pointer is over.
function columnElement(state, column) {
  const list = {
    scrollTop: 0,
    getBoundingClientRect: () => ({ top: 0, left: 0, right: 300, bottom: 500 }),
    querySelectorAll: () => column.records.filter((record) => record.id !== state.data.lifted).map((record, at) => ({ offsetTop: at * 100, offsetHeight: 100 })),
  }
  const element = {
    dataset: { key: column.key },
    getBoundingClientRect: () => ({ top: 0, left: 0 }),
    closest: (selector) => (selector === '.column' ? element : null),
    querySelector: (selector) => (selector === '.column-cards' ? list : null),
  }
  return element
}

function lift(state, board, record, column) {
  state.pick(press(), record, column)
  const {drag} = board
  assert.ok(drag, 'a card can be picked up')
  drag.start()
  return drag
}

function moveOver(state, drag, column, y) {
  globalThis.document = { elementsFromPoint: () => [columnElement(state, column)] }
  drag.move(0, y)
}

test('Undo of a move takes back what the move changed, and nothing of what others saved before it or since', async () => {
  await withBoard({ sequenced: true, more: { tags: [5], state: 'waiting' } }, async ({ state, server, board }) => {
    const [from, to] = state.data.columns
    const card = server.records.get(1)
    Object.assign(card, { name: 'as Ada calls it', tags: [5, 6] }) // the board has not shown it yet
    server.stageRules.push((one) => Object.assign(one, { state: 'going', tags: [...one.tags.filter((tag) => tag !== 5), 7] }))
    await state.moveTo(from.records[0], from, to)
    assert.equal(to.records.find((one) => one.id === 1).state, 'going') // the card shows what else the move changed
    server.stageRules.pop()
    card.name = 'and once more'
    card.tags.push(8)
    await board.undos[0].undo()
    const { moved, ids } = server.calls.at(-1).body
    assert.deepEqual(ids, [1, 2, 3]) // to the place it had
    assert.deepEqual(moved, { id: 1, values: { state: 'waiting', stage_id: 1, tags: [[4, 5], [3, 7]] }, was: { state: 'going', stage_id: 2 } })
    assert.deepEqual([card.name, card.state, card.stage_id], ['and once more', 'waiting', 1])
  })
})

test('Undo that is refused, since somebody moved the card on, leaves it where they put it', async () => {
  await withBoard({}, async ({ state, server, board }) => {
    const [from, to] = state.data.columns
    await state.moveTo(from.records[0], from, to)
    server.clash()
    await board.undos[0].undo()
    assert.deepEqual(server.calls.at(-2).body, { ids: [1], values: { stage_id: 1 }, was: { stage_id: 2 } })
    assert.equal(board.errors[0].kind, 'ChangedMeanwhile')
    assert.deepEqual(idsIn(state.data.columns[1]), [4, 1])
    assert.equal(state.data.columns[1].records.find((one) => one.id === 1).name, 'Theirs')
  })
})

test('a column named twice before the server answered keeps the last name it took, and each column its own', async () => {
  await withBoard({}, async ({ state, board }) => {
    const [first, second] = state.data.columns
    const answers = []
    board.model = () => new Promise((answer, refuse) => {
      answers.push({ answer, refuse })
    })
    const naming = [[first, 'A'], [first, 'B'], [second, 'C']].map(([column, name]) => {
      state.startNaming(column)
      state.data.typed = name
      return state.rename(column)
    })
    assert.deepEqual([first.label, second.label], ['B', 'C'])
    answers[1].answer({ ok: true })
    answers[2].refuse(new Error('no'))
    answers[0].answer({ ok: true })
    await Promise.all(naming)
    assert.deepEqual([first.label, second.label], ['B', 'Done'])
  })
})

test('a card in a column that keeps no order is not put in a new place within it', async () => {
  await withBoard({}, async ({ state, server, board }) => {
    assert.equal(state.movable, true)
    const [column] = state.data.columns
    const drag = lift(state, board, column.records[0], column)
    moveOver(state, drag, state.data.columns[0], 1000)
    assert.deepEqual(idsIn(state.data.columns[0]), [1, 2, 3])
    await drag.drop()
    assert.deepEqual(idsIn(state.data.columns[0]), [1, 2, 3])
    assert.deepEqual(server.calls, [])
  })
})

test('a card dragged out of its column and back again is put back as the server has it', async () => {
  await withBoard({}, async ({ state, server, board }) => {
    const drag = lift(state, board, state.data.columns[0].records[0], state.data.columns[0])
    moveOver(state, drag, state.data.columns[1], 1000)
    moveOver(state, drag, state.data.columns[0], 1000)
    assert.deepEqual(idsIn(state.data.columns[0]), [2, 3, 1])
    const before = server.asked.length
    await drag.drop()
    assert.deepEqual(idsIn(state.data.columns[0]), [1, 2, 3])
    assert.ok(server.asked.length > before, 'the board asks again after a move that saved nothing')
    assert.deepEqual(server.calls, [])
  })
})

test('a card still moves to another column where no order field is kept', async () => {
  await withBoard({}, async ({ state, server, board }) => {
    const drag = lift(state, board, state.data.columns[0].records[0], state.data.columns[0])
    moveOver(state, drag, state.data.columns[1], 1000)
    assert.deepEqual(idsIn(state.data.columns[1]), [4, 1])
    await drag.drop()
    assert.deepEqual(server.calls[0], { action: 'write', body: { ids: [1], values: { stage_id: 2 }, was: { stage_id: 1 } } })
    assert.deepEqual(server.calls.map((call) => call.action), ['write', 'read'])
    assert.deepEqual(idsIn(state.data.columns[1]), [4, 1])
    assert.equal(state.data.columns[1].records.find((one) => one.id === 1).stage_id, 2)
    assert.equal(board.undos.length, 1)
    assert.deepEqual(server.columns, { 1: [2, 3], 2: [4, 1] })
  })
})

test('a board with a sequence field sends the new order within the column', async () => {
  await withBoard({ sequenced: true }, async ({ state, server, board }) => {
    const [column] = state.data.columns
    const drag = lift(state, board, column.records[0], column)
    moveOver(state, drag, state.data.columns[0], 1000)
    assert.deepEqual(idsIn(state.data.columns[0]), [2, 3, 1])
    await drag.drop()
    assert.deepEqual(server.calls, [{ action: 'resequence', body: { ids: [2, 3, 1], moved: { id: 1, values: {}, was: {} } } }])
    assert.deepEqual(idsIn(state.data.columns[0]), [2, 3, 1])
    assert.deepEqual(server.columns[1], [2, 3, 1])
  })
})

test('a board sorted by another order keeps no new order within a column', async () => {
  await withBoard({ sequenced: true, order: 'name asc' }, async ({ state, server, board }) => {
    const [column] = state.data.columns
    const drag = lift(state, board, column.records[0], column)
    moveOver(state, drag, state.data.columns[0], 1000)
    assert.deepEqual(idsIn(state.data.columns[0]), [1, 2, 3])
    await drag.drop()
    assert.deepEqual(idsIn(state.data.columns[0]), [1, 2, 3])
    assert.deepEqual(server.calls, [])
  })
})

test('Move to… sends the same move as a drop, to the chosen column and no other', async () => {
  let dropped
  await withBoard({}, async ({ state, server, board }) => {
    const [from] = state.data.columns
    const [, to] = state.data.columns
    const drag = lift(state, board, from.records[0], from)
    moveOver(state, drag, to, 1000)
    await drag.drop()
    dropped = server.calls
  })
  await withBoard({ may: { create: true, write: true, unlink: false } }, async ({ state, server, board }) => {
    const [from] = state.data.columns
    const [, to] = state.data.columns
    assert.deepEqual(state.movesFor(from).map((one) => one.key), ['2'], 'only the other columns are offered')
    assert.deepEqual(state.movesFor(to).map((one) => one.key), ['1'])
    assert.equal(state.hasMenu, true, 'a card with only Move to… still has its menu')
    await state.moveTo(from.records[0], from, to)
    assert.deepEqual(server.calls, dropped, 'the menu makes the same server request as the drop')
    assert.deepEqual(server.calls[0], { action: 'write', body: { ids: [1], values: { stage_id: 2 }, was: { stage_id: 1 } } })
    assert.deepEqual(idsIn(state.data.columns[0]), [2, 3])
    assert.deepEqual(idsIn(state.data.columns[1]), [4, 1])
    assert.equal(board.undos.length, 1)
  })
})

test('Move to… puts the card at the end of another column that keeps an order', async () => {
  await withBoard({ sequenced: true }, async ({ state, server }) => {
    const [from] = state.data.columns
    const [, to] = state.data.columns
    await state.moveTo(from.records[0], from, to)
    assert.deepEqual(server.calls[0], { action: 'resequence', body: { ids: [4, 1], moved: { id: 1, values: { stage_id: 2 }, was: { stage_id: 1 } } } })
    assert.deepEqual(idsIn(state.data.columns[0]), [2, 3])
    assert.deepEqual(idsIn(state.data.columns[1]), [4, 1])
  })
})

test('a card field changed in place says what it showed, and a clash puts theirs in the card', async () => {
  await withBoard({ clash: true }, async ({ state, server, board }) => {
    const [card] = state.data.columns[0].records
    await state.change(card, 'name', 'Mine')
    assert.deepEqual(server.calls[0], { action: 'write', body: { ids: [1], values: { name: 'Mine' }, was: { name: 'One' } } })
    assert.equal(card.name, 'Theirs', 'the card shows what the server has now')
    assert.equal(board.errors[0].kind, 'ChangedMeanwhile')
  })
})

test('a card move changed meanwhile puts the card back, reads it again and shows the server message', async () => {
  await withBoard({ sequenced: true, clash: true }, async ({ state, server, board }) => {
    const [from] = state.data.columns
    const [, to] = state.data.columns
    const drag = lift(state, board, from.records[0], from)
    moveOver(state, drag, to, 1000)
    await drag.drop()
    assert.deepEqual(server.calls[0], { action: 'resequence', body: { ids: [4, 1], moved: { id: 1, values: { stage_id: 2 }, was: { stage_id: 1 } } } })
    assert.deepEqual(idsIn(state.data.columns[0]), [1, 2, 3], 'the card is back in its own column and order')
    assert.deepEqual(idsIn(state.data.columns[1]), [4])
    assert.equal(state.data.columns[0].count, 3)
    assert.equal(state.data.columns[1].count, 1)
    assert.deepEqual(server.calls[1], { action: 'read', body: { ids: [1], fields: ['name', 'stage_id', 'sequence'] } })
    assert.equal(state.data.columns[0].records.find((one) => one.id === 1).name, 'Theirs', 'the card is what the server has now')
    assert.equal(board.errors.length, 1)
    assert.match(board.errors[0].message, /Somebody else saved this record since it was shown here/u)
    assert.equal(board.undos.length, 0)
  })
})

test('Move to… is absent where dragging is absent, including where the card may not move', async () => {
  const none = { create: true, write: true, unlink: false }
  await withBoard({ draggable: false, may: none }, async ({ state }) => {
    assert.equal(state.movable, false)
    assert.deepEqual(state.movesFor(state.data.columns[0]), [])
    assert.equal(state.hasMenu, false, 'nothing else to offer leaves no card menu')
  })
  await withBoard({ may: { create: true, write: false, unlink: false } }, async ({ state }) => {
    assert.equal(state.movable, false)
    assert.deepEqual(state.movesFor(state.data.columns[0]), [])
    assert.equal(state.hasMenu, false)
  })
  await withBoard({ grouped: false, may: none }, async ({ state }) => {
    assert.equal(state.movable, false)
    assert.deepEqual(state.movesFor(state.data.columns[0]), [])
    assert.equal(state.hasMenu, false)
  })
})

test('a Move to… the server refuses shows the refusal and puts the card back like a refused drop', async () => {
  let refused
  await withBoard({ refuse: true }, async ({ state, board }) => {
    const [from] = state.data.columns
    const drag = lift(state, board, from.records[0], from)
    moveOver(state, drag, state.data.columns[1], 1000)
    await drag.drop()
    refused = board.errors.map((one) => one.message)
    assert.deepEqual(refused, ['Access denied'])
    assert.deepEqual(idsIn(state.data.columns[0]), [1, 2, 3])
    assert.deepEqual(idsIn(state.data.columns[1]), [4])
    assert.equal(board.undos.length, 0)
  })
  await withBoard({ refuse: true }, async ({ state, board }) => {
    const [from] = state.data.columns
    const [, to] = state.data.columns
    await state.moveTo(from.records[0], from, to)
    assert.deepEqual(board.errors.map((one) => one.message), refused)
    assert.deepEqual(idsIn(state.data.columns[0]), [1, 2, 3])
    assert.deepEqual(idsIn(state.data.columns[1]), [4])
    assert.equal(board.undos.length, 0)
  })
})

test('the card menu draws Move to… only when the board passes moves, which only a movable board does', () => {
  const card = sourceOf(new URL('../src/boards/KanbanCard.vue', import.meta.url))
  assert.match(
    card,
    /<template v-if="moves\.length">[\s\S]*?\{\{ t\('Move to…'\) \}\}[\s\S]*?<div v-if="moving" class="card-move-list">[\s\S]*?v-for="other in moves"[\s\S]*?@click="\$emit\('move', other\)"/u,
  )
  const view = sourceOf(componentFile)
  assert.match(view, /const movesFor = \(column\) => \(movable\.value \? data\.columns\.filter\(\(one\) => one\.key !== column\.key\) : \[\]\)/u)
  assert.match(view, /:moves="movesFor\(column\)"/u)
  assert.match(view, /@move="moveTo\(record, column, \$event\)"/u)
  const css = readFileSync(new URL('../src/boards/boards.css', import.meta.url), 'utf8')
  assert.match(css, /\.card-move-list \{\s*display: grid;/u)
})

test('a card\'s button calls its method on the card and follows what that said', async () => {
  await withBoard({}, async ({ state, board, server }) => {
    board.answer = { type: 'ir.actions.act_window_close' }
    const before = server.asked.length
    await board.given.press(state.data.columns[0].records[0], { type: 'object', name: 'start' })
    assert.deepEqual(server.calls, [{ action: 'call/start', body: { ids: [1] } }])
    assert.deepEqual(board.followed, [board.answer])
    assert.ok(server.asked.length > before, 'the board is read again')
  })
})

test('a column starts folded where its stage says so, says how many cards it has, and stays as the person left it', async () => {
  await withBoard({ folded: [2] }, async ({ state, board }) => {
    const folds = () => state.data.columns.map((column) => column.folded)
    const [, done] = state.data.columns
    assert.deepEqual([folds(), done.records.length, done.count, state.headText(done)(done.count)], [[false, true], 0, 1, '1'])
    await state.fold(done)
    await state.fold(state.data.columns[0])
    assert.deepEqual([folds(), idsIn(done)], [[true, false], [4]])
    const readAgain = async (quiet) => {
      await board.again(quiet)
      return [folds(), idsIn(state.data.columns[1])]
    }
    assert.deepEqual(await readAgain(true), [[true, false], [4]])
    assert.deepEqual(await readAgain(false), [[true, false], [4]], 'for another search')
    // Folded while the board is being read: the columns that were read do not open it again.
    const reading = board.again(true)
    await state.fold(state.data.columns[1])
    await reading
    assert.deepEqual(folds(), [true, true])
  })
})

test('a board of very many columns shows the first of them, counts every card, and gives more when asked', async () => {
  await withBoard({ many: 100 }, async ({ state, server }) => {
    assert.equal(state.data.columns.length, 80)
    assert.equal(state.data.cut, true)
    assert.equal(state.data.count, server.records.size)
    await state.widen()
    assert.equal(state.data.columns.length, 100)
    assert.equal(state.data.cut, false)
    assert.deepEqual(server.asked.filter((one) => one.action === 'read_group' && one.body.expand).map((one) => one.body.limit), [80, 160])
  })
  await withBoard({ many: 80 }, async ({ state, server }) => {
    assert.equal(state.data.cut, false)
    assert.ok(server.asked.every((one) => one.action !== 'count')) // the columns have said it
  })
})
