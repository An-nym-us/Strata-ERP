// Unit tests of texts for emails that name fields: cut into pieces, put together again, and what their fields are called.
import assert from 'node:assert/strict'
import { test } from 'node:test'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { api } = await import('../src/server/api.js')
const { choicesOf, labelOf, languageName, piecesOf, writtenIn } = await import('../src/fields/letter-text.js')

const FIELDS = {
  order: [
    { name: 'partner_id', label: 'Customer', type: 'many2one', model: 'person' },
    { name: 'secret_id', label: 'Secret', type: 'many2one', model: 'hidden' },
    { name: 'amount', label: 'Amount', type: 'monetary' },
    { name: 'photo', label: 'Photo', type: 'many2one', file: 'image', model: 'file' },
    { name: 'data', label: 'Data', type: 'json' },
    { name: 'line_ids', label: 'Lines', type: 'one2many', model: 'person' },
  ],
  person: [{ name: 'name', label: 'Name', type: 'char' }],
}
api.model = (model) => (FIELDS[model] ? Promise.resolve({ fields: FIELDS[model] }) : Promise.reject(new Error('no such model')))

test('a text is cut into words and fields, and only whole pairs of braces make one', () => {
  assert.deepEqual(piecesOf('Dear {{ partner_id.name }},\n{{amount}}'), [{ text: 'Dear ' }, { path: 'partner_id.name' }, { text: ',\n' }, { path: 'amount' }])
  assert.deepEqual(piecesOf('a {{ b'), [{ text: 'a {{ b' }])
  assert.deepEqual(piecesOf(null), [])
})

test('a field is called what its form calls it, through links, and by its path where it is not there', async () => {
  assert.equal(await labelOf('order', 'partner_id.name'), 'Customer › Name')
  assert.equal(await labelOf('order', 'amount'), 'Amount')
  await Promise.all(['nothing', 'amount.name', 'secret_id.name', ''].map(async (path) => {
    assert.equal(await labelOf('order', path), path)
  }))
})

test('what can be chosen: what a person can read, and what stands behind a link they may follow', async () => {
  const choices = await choicesOf('order')
  assert.deepEqual(choices.map((one) => one.name), ['amount', 'partner_id', 'secret_id'])
  assert.deepEqual(choices[1].parts, ['', { name: 'name', label: 'Name' }])
  assert.deepEqual(choices[2].parts, [])
})

test('what stands in the box is the text the server keeps, however the browser wrote its lines', () => {
  const text = (data) => ({ nodeType: 3, data })
  const node = (nodeName, childNodes, dataset = {}) => ({ nodeType: 1, nodeName, childNodes, dataset })
  const mark = node('SPAN', [text('Customer')], { path: 'partner_id' })
  assert.equal(writtenIn(node('DIV', [text('Dear '), mark, text('​,'), node('BR', []), text('a')])), 'Dear {{partner_id}},\na')
  assert.equal(writtenIn(node('DIV', [text('one'), node('DIV', [text('two')]), node('DIV', [node('BR', [])]), node('DIV', [text('three\n\n')])])), 'one\ntwo\n\nthree')
})

test('a language by its name, and nothing for what is none', () => {
  assert.equal(languageName('fr', 'en'), 'French')
  assert.match(languageName('fr_BE', 'en'), /French/u)
  for (const wrong of ['', null, 'xx', 'not a language']) {
    assert.equal(languageName(wrong, 'en'), '')
  }
})
