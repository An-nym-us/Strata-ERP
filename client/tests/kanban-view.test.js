// Unit tests of a board's card dragging: a within-column move is kept only where the model
// keeps its order, cards still move between columns without it, and a move nothing saved
// is put back in the order the server has.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'
import { createApp } from './drawing.js'
import { loadComponent, moduleOf } from './component.js'
Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { parseXml } = await import('../src/views/xml.js')
const componentFile = new URL('../src/boards/KanbanView.vue', import.meta.url)

const stubs = {
  '../search/search.js': moduleOf('export function useSearch() { return globalThis.__board.search }'),
  '../shared/store.js': moduleOf(`
    export async function attempt(work) {
      try { return await work() } catch (problem) { globalThis.__board.errors.push(problem); return undefined }
    }
    export function loadViews() { return Promise.resolve({ may: {} }) }
    export function offerUndo(text, undo) { globalThis.__board.undos.push({ text, undo }) }
    export function sure() { return Promise.resolve(true) }
  `),
  '../server/api.js': moduleOf('export const api = { model: (...args) => globalThis.__board.model(...args) }'),
  '../shared/drag.js': moduleOf('export function dragFrom(event, handlers) { globalThis.__board.drag = handlers }'),
  '../shared/texts.js': moduleOf('export function t(text) { return text }'),
}

const KanbanView = await loadComponent(componentFile, stubs)


async function settle(check) {
  for (let tries = 0; tries < 200; tries += 1) {
    if (check()) {
      return
    }
    await new Promise((resolve) => setImmediate(resolve))
  }
  assert.fail('the board did not finish loading')
}

let boards = 0

// A board of two columns with a server that remembers the records and their order in each.
async function openBoard({ sequenced = false, order = '', draggable = true, grouped = true, refuse = false, clash = false, may: rights = { create: true, write: true, unlink: true } } = {}) {
  const fields = {
    name: { name: 'name', type: 'char' },
    stage_id: { name: 'stage_id', type: 'many2one', model: 'board.stage' },
  }
  if (sequenced) {
    fields.sequence = { name: 'sequence', type: 'integer', readonly: false }
  }
  const records = new Map([
    [1, { id: 1, name: 'One', stage_id: 1, ...(sequenced ? { sequence: 10 } : {}) }],
    [2, { id: 2, name: 'Two', stage_id: 1, ...(sequenced ? { sequence: 20 } : {}) }],
    [3, { id: 3, name: 'Three', stage_id: 1, ...(sequenced ? { sequence: 30 } : {}) }],
    [4, { id: 4, name: 'Four', stage_id: 2, ...(sequenced ? { sequence: 40 } : {}) }],
  ])
  const columns = { 1: [1, 2, 3], 2: [4] }
  const calls = []
  const asked = []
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
    Object.assign(records.get(id), values)
    if (Object.hasOwn(values, 'stage_id')) {
      place(id, values.stage_id)
    }
  }
  const ask = async (model, action, body) => {
    asked.push({ action, body })
    if (action === 'read_group') {
      return { groups: Object.keys(columns).map((key) => [[Number(key), key === '1' ? 'New' : 'Done'], columns[key].length]) }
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
  const cameMeanwhile = (id) => {
    if (!clashLeft) {
      return null
    }
    clashLeft = false
    records.get(id).name = 'Theirs'
    return Object.assign(new Error('Somebody else saved this record since it was shown here.'), {
      kind: 'ChangedMeanwhile',
      details: { theirs: { stage_id: records.get(id).stage_id }, by: { id: 2, name: 'Ada' } },
    })
  }
  const model = async (name, action, body) => {
    calls.push({ action, body })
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
      const clashProblem = moved.id !== undefined ? cameMeanwhile(moved.id) : null
      if (clashProblem) {
        throw clashProblem
      }
      if (moved.id !== undefined && moved.values) {
        setValues(moved.id, moved.values)
      }
      if (body.ids && body.ids.length) {
        const target = moved.id !== undefined ? String(records.get(moved.id).stage_id) : Object.keys(columns).find((key) => body.ids.every((id) => columns[key].includes(id)))
        if (target !== undefined) {
          columns[target] = [...body.ids]
        }
      }
      return { ok: true }
    }
    if (action === 'read') {
      return { records: body.ids.map((id) => ({ ...records.get(id) })) }
    }
    throw new Error(`the board sent an unexpected ${action}`)
  }
  const board = {
    search: {
      live: { ask, begin: () => {}, state: { lit: new Set() } },
      grouping: { value: '' },
      view: { order },
      domain: () => [],
      open: async () => {},
      openNew: () => {},
      openAction: async () => {},
    },
    model,
    errors: [],
    undos: [],
    drag: null,
  }
  globalThis.__board = board
  globalThis.window = { addEventListener() {}, removeEventListener() {} }
  const screens = {
    fields,
    kanban: parseXml(`<kanban${grouped ? ' default_group_by="stage_id"' : ''}${draggable ? '' : ' records_draggable="0"'}><field name="name"/><field name="stage_id"/></kanban>`),
    may: rights,
  }
  const action = { id: ++boards, active: 1, res_model: 'board.card', context: {}, names: {} }
  const app = createApp({ ...KanbanView, render: () => null }, { action, screens, trail: {}, kind: 'kanban', crumbs: [] })
  app.mount({})
  const state = app._instance.setupState
  await settle(() => state.data.ready && state.data.columns.length > 0 && state.data.columns.every((column) => !column.loading))
  return { app, state, board, server: { calls, asked, records, columns } }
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
  const drag = board.drag
  assert.ok(drag, 'a card can be picked up')
  drag.start()
  return drag
}

function moveOver(state, drag, column, y) {
  globalThis.document = { elementsFromPoint: () => [columnElement(state, column)] }
  drag.move(0, y)
}

test('a card in a column that keeps no order is not put in a new place within it', async () => {
  await withBoard({}, async ({ state, server, board }) => {
    assert.equal(state.movable, true)
    const column = state.data.columns[0]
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
    const column = state.data.columns[0]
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
    const column = state.data.columns[0]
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
    const from = state.data.columns[0]
    const to = state.data.columns[1]
    const drag = lift(state, board, from.records[0], from)
    moveOver(state, drag, to, 1000)
    await drag.drop()
    dropped = server.calls
  })
  await withBoard({ may: { create: true, write: true, unlink: false } }, async ({ state, server, board }) => {
    const from = state.data.columns[0]
    const to = state.data.columns[1]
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
    const from = state.data.columns[0]
    const to = state.data.columns[1]
    await state.moveTo(from.records[0], from, to)
    assert.deepEqual(server.calls[0], { action: 'resequence', body: { ids: [4, 1], moved: { id: 1, values: { stage_id: 2 }, was: { stage_id: 1 } } } })
    assert.deepEqual(idsIn(state.data.columns[0]), [2, 3])
    assert.deepEqual(idsIn(state.data.columns[1]), [4, 1])
  })
})

test('a card field changed in place says what it showed, and a clash puts theirs in the card', async () => {
  await withBoard({ clash: true }, async ({ state, server, board }) => {
    const card = state.data.columns[0].records[0]
    await state.change(card, 'name', 'Mine')
    assert.deepEqual(server.calls[0], { action: 'write', body: { ids: [1], values: { name: 'Mine' }, was: { name: 'One' } } })
    assert.equal(card.name, 'Theirs', 'the card shows what the server has now')
    assert.equal(board.errors[0].kind, 'ChangedMeanwhile')
  })
})

test('a card move changed meanwhile puts the card back, reads it again and shows the server message', async () => {
  await withBoard({ sequenced: true, clash: true }, async ({ state, server, board }) => {
    const from = state.data.columns[0]
    const to = state.data.columns[1]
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
    assert.match(board.errors[0].message, /Somebody else saved this record since it was shown here/)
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
    const from = state.data.columns[0]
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
    const from = state.data.columns[0]
    const to = state.data.columns[1]
    await state.moveTo(from.records[0], from, to)
    assert.deepEqual(board.errors.map((one) => one.message), refused)
    assert.deepEqual(idsIn(state.data.columns[0]), [1, 2, 3])
    assert.deepEqual(idsIn(state.data.columns[1]), [4])
    assert.equal(board.undos.length, 0)
  })
})

test('the card menu draws Move to… only when the board passes moves, which only a movable board does', () => {
  const card = readFileSync(new URL('../src/boards/KanbanCard.vue', import.meta.url), 'utf8')
  assert.match(
    card,
    /<template v-if="moves\.length">[\s\S]*?\{\{ t\('Move to…'\) \}\}[\s\S]*?<div v-if="moving" class="card-move-list">[\s\S]*?v-for="other in moves"[\s\S]*?@click="\$emit\('move', other\)"/,
  )
  const view = readFileSync(componentFile, 'utf8')
  assert.match(view, /const movesFor = \(column\) => \(movable\.value \? data\.columns\.filter\(\(one\) => one\.key !== column\.key\) : \[\]\)/)
  assert.match(view, /:moves="movesFor\(column\)"/)
  assert.match(view, /@move="moveTo\(record, column, \$event\)"/)
  const css = readFileSync(new URL('../src/boards/boards.css', import.meta.url), 'utf8')
  assert.match(css, /\.card-move-list \{\s*display: grid;/)
})
