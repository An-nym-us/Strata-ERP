// Unit tests of the import dialog's file reading: when a sheet or separator is chosen while another
// read is on its way, only the newest answer sets the file and the preview.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { loadComponent } from './component.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { api } = await import('../src/server/api.js')

const dialogFile = new URL('../src/exchange/ImportDialog.vue', import.meta.url)

const ImportDialog = await loadComponent(dialogFile)
const settle = () => new Promise((done) => setImmediate(done))

function answerLater() {
  let resolve
  let reject
  const promise = new Promise((done, fail) => {
    resolve = done
    reject = fail
  })
  return { promise, resolve, reject }
}

test('a slower earlier read does not replace the newest sheet, separator and rows', async () => {
  const answers = []
  const actualModel = api.model
  const actualSheets = api.sheets
  api.model = async (model, action) => {
    assert.equal(action, 'fields_get')
    return { fields: [{ name: 'name', label: 'Name', type: 'char' }, { name: 'price', label: 'Price', type: 'float' }] }
  }
  api.sheets = (action, body) => {
    assert.equal(action, 'read')
    const answer = answerLater()
    answers.push({ ...answer, body })
    return answer.promise
  }
  try {
    const events = []
    const warn = console.warn
    console.warn = () => {}
    let view
    try {
      view = ImportDialog.setup({ model: 'm', name: 'Thing' }, { emit: (name, ...rest) => events.push([name, ...rest]) })
    } finally {
      console.warn = warn
    }
    await settle()
    assert.deepEqual(view.options.value.map((one) => one.name), ['id', '.id', 'name', 'price'])
    view.file.data = 'packed'
    view.file.sheets = ['One', 'Two']
    const first = view.read({ sheet: 'One' })
    const second = view.read({ sheet: 'Two' })
    assert.equal(answers.length, 2)
    assert.equal(answers[0].body.sheet, 'One')
    assert.equal(answers[1].body.sheet, 'Two')
    assert.equal(view.busy.value, 'read')

    // The earlier read answers while the newest is still running: nothing of it is shown and it is not done.
    answers[0].resolve({ sheets: ['One', 'Two'], sheet: 'One', separator: ',', rows: [['Name', 'Price'], ['First', '1']] })
    await settle()
    assert.equal(view.busy.value, 'read')
    assert.equal(view.file.sheet, '')
    assert.equal(view.file.separator, null)
    assert.deepEqual(view.rows.value, [])

    // The newest read sets everything, and finishes.
    answers[1].resolve({ sheets: ['One', 'Two'], sheet: 'Two', separator: ';', rows: [['Name', 'Price'], ['Second', '2']] })
    await settle()
    assert.equal(view.busy.value, '')
    assert.deepEqual([view.file.sheet, view.file.separator], ['Two', ';'])
    assert.deepEqual(view.rows.value, [['Second', '2']])
    assert.deepEqual(view.names.value, ['name', 'price'])
    await Promise.all([first, second])
    assert.deepEqual(events, [])
  } finally {
    api.model = actualModel
    api.sheets = actualSheets
  }
})

test('a failed newest read clears its busy state, and an older answer arriving then changes nothing', async () => {
  const answers = []
  const actualModel = api.model
  const actualSheets = api.sheets
  api.model = async () => ({ fields: [{ name: 'name', label: 'Name', type: 'char' }] })
  api.sheets = (action, body) => {
    const answer = answerLater()
    answers.push({ ...answer, body })
    return answer.promise
  }
  const actualSetTimeout = globalThis.setTimeout
  globalThis.setTimeout = () => 0 // the message bar's timer would keep the test process waiting
  try {
    const warn = console.warn
    console.warn = () => {}
    let view
    try {
      view = ImportDialog.setup({ model: 'm', name: 'Thing' }, { emit: () => {} })
    } finally {
      console.warn = warn
    }
    await settle()
    view.file.data = 'packed'
    view.file.sheets = ['One', 'Two']
    const first = view.read({ sheet: 'One' })
    const second = view.read({ sheet: 'Two' })
    answers[1].reject(new Error('the newest read failed'))
    await settle()
    assert.equal(view.busy.value, '')
    answers[0].resolve({ sheets: ['One', 'Two'], sheet: 'One', separator: ',', rows: [['Name'], ['Old']] })
    await settle()
    assert.equal(view.file.sheet, '')
    assert.deepEqual(view.rows.value, [])
    await Promise.all([first, second])
  } finally {
    globalThis.setTimeout = actualSetTimeout
    api.model = actualModel
    api.sheets = actualSheets
  }
})
