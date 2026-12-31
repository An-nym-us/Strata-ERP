// Unit tests of a whole form with an amount and with days that have limits: the currency is read for the sign and never saved, and a
// day that is not allowed stops the save.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { mountForm } from './form-screen.js'

const { inTurn } = await import('../src/shared/in-turn.js')
const { parseXml } = await import('../src/views/xml.js')

const fields = {
  price: { name: 'price', label: 'Price', type: 'monetary', currency_field: 'coin' },
  coin: { name: 'coin', label: 'Currency', type: 'many2one', model: 'res.currency' },
  due: { name: 'due', label: 'Due', type: 'date' },
}
const arch = parseXml(`<form><field name="price"/><notebook><page string="One"><field name="price"/></page><page string="Two"><field name="due" options="{'max_date': '2026-12-31'}"/></page></notebook></form>`)
const RECORD = { id: 1, price: 5, coin: { id: 2, name: 'EUR' }, due: '2027-05-05' }

// The form of the record, or of a new one where `id` is 0: what mountForm gives, and what was asked of the server.
async function openForm({ id = 1, known = fields, answer = { value: {}, warning: null } } = {}) {
  const calls = []
  const model = async (_model, action, body) => {
    calls.push([action, structuredClone(body)])
    return { read: { records: [Object.fromEntries(Object.entries(RECORD).filter(([name]) => name === 'id' || known[name]))] }, default_get: { values: { coin: { id: 2, name: 'EUR' } } }, onchange: answer, create: { id: 9 } }[action] || { ok: true }
  }
  const props = {
    model: 'm',
    screens: { fields: known, form: arch, may: { create: true, write: true, unlink: true }, actions: [], documents: [], printers: [] },
    recordId: id || null,
    action: null,
    trail: { action: 1, record: id || null, links: [], from: null },
    crumbs: [],
  }
  const got = await mountForm(props, { model })
  return { ...got, sent: (action) => calls.filter(([name]) => name === action).map(([, body]) => body) }
}

test('the currency of an amount is read with the form, told to the model, and never saved nor a change of its own', async () => {
  const { app, state, form, sent } = await openForm()
  try {
    assert.deepEqual(sent('read')[0].fields, ['price', 'due', 'coin'])
    form.setValue('coin', { id: 3, name: 'JPY' }) // what the model may answer
    assert.equal(state.dirty, false)
    form.setValue('price', 7)
    await form.commit('price')
    assert.equal(sent('onchange')[0].values.coin, 3)
    assert.equal(await state.save(), true)
    assert.deepEqual(sent('write')[0].values, { price: 7 })
  } finally {
    app.unmount()
  }
})

test('another currency the model answers is taken over where it is worked out, and not where the form would not save it', async () => {
  const answer = { value: { coin: { id: 3, name: 'JPY' }, due: '2026-02-02' }, warning: null }
  await inTurn([[false, 2], [true, 3]], async ([readonly, coin]) => {
    const { app, form } = await openForm({ known: { ...fields, coin: { ...fields.coin, readonly } }, answer })
    form.setValue('price', 7)
    await form.commit('price')
    assert.deepEqual([form.values.coin.id, form.values.due], [coin, '2026-02-02'])
    app.unmount()
  })
})

test('a currency that is kept from the person is not asked for', async () => {
  const { app, sent } = await openForm({ known: { price: fields.price, due: fields.due } })
  assert.deepEqual(sent('read')[0].fields, ['price', 'due'])
  app.unmount()
})

test('a new record has the currency it starts with, and leaves it to the server to keep it', async () => {
  const { app, state, form, sent } = await openForm({ id: 0 })
  try {
    assert.deepEqual(form.values.coin, { id: 2, name: 'EUR' })
    form.setValue('price', 7)
    await state.save()
    assert.deepEqual(sent('create')[0].values, { price: 7 })
  } finally {
    app.unmount()
  }
})

test('a day that is not allowed stops the save and its page is shown, and an old one nobody touched does not', async () => {
  const { app, state, form, sent } = await openForm()
  try {
    form.setValue('price', 7)
    assert.equal(await state.save(), true, 'the old day is after the limit, and nobody changed it')
    form.setValue('due', '2027-06-06')
    assert.equal(await state.save(), false)
    assert.equal(globalThis.__form.notices.at(-1), 'Due: This may not be after 12/31/2026.')
    assert.deepEqual([sent('write').length, Object.values(form.tabs)], [1, ['Two']])
    form.setValue('due', '2026-06-06')
    assert.equal(await state.save(), true)
    assert.deepEqual(sent('write')[1].values, { due: '2026-06-06' })
  } finally {
    app.unmount()
  }
})
