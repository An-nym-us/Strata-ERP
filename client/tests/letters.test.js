// Unit tests of a letter that a button of the form gets ready: its receiver, its text and the record's document.
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { api } = await import('../src/server/api.js')
const { letterFor, newLetter } = await import('../src/chatter/chatter.js')
const { chooseReceiver, prepareLetter } = await import('../src/chatter/letters.js')

const BOB = { id: 7, name: 'Bob', email: 'bob@customer.example', reason: 'customer' }
const EVE = { id: 8, name: 'Eve', email: 'eve@customer.example', reason: 'took part' }
const record = { model: 'sale.order', id: 3 }
const change = (letter, changes) => Object.assign(letter, changes)
let asked = []
beforeEach(() => {
  asked = []
  api.call = (model, ids, method, args) => {
    asked.push([method, model, ids[0], ...args])
    return Promise.resolve(JSON.stringify({ subject: 'Quotation S00003', text: 'Hello Bob' }))
  }
  api.model = (model, what, values) => {
    asked.push([what, model, values.ids[0], values.document])
    return values.document === 99 ? Promise.reject(new Error('no such document')) : Promise.resolve({ id: 41, name: 'S00003.pdf' })
  }
})
const prepare = (letter, wanted, people = [BOB, EVE]) => prepareLetter({ record, letter, change, offers: { people } }, wanted)

test('the customer, the text and the document are put in, and nobody else is chosen', async () => {
  const letter = newLetter()
  await prepare(letter, { text: 11, document: 22 })
  assert.deepEqual(letter.to, [BOB])
  assert.equal(letter.text, 'Hello Bob')
  assert.equal(letter.subject, 'Quotation S00003')
  assert.deepEqual(letter.files, [{ id: 41, name: 'S00003.pdf', document: 22 }])
  assert.equal(letter.making, 0)
  assert.deepEqual(asked, [['message_text', 'sale.order', 3, 11, [7]], ['print', 'sale.order', 3, 22]])
  assert.deepEqual(letterFor(letter, 'comment'), { body: 'Hello Bob', kind: 'comment', mentions: [], files: [41], document: true, partners: [7], addresses: [], subject: 'Quotation S00003' })
})

test('pressed twice, or once something was written, nothing is put in again and no word is lost', async () => {
  const letter = change(newLetter(), { text: 'Dear Bob', to: [EVE, BOB], files: [{ id: 40, document: 22 }] })
  await prepare(letter, { text: 11, document: 22 })
  assert.deepEqual([letter.text, letter.to, letter.files.length, asked], ['Dear Bob', [EVE, BOB], 1, []])
})

test('a button without a text or a document asks for none, and a document that cannot be made stops no letter', async () => {
  const letter = newLetter()
  await prepare(letter, { text: 0, document: 0 })
  assert.deepEqual([letter.text, letter.files, asked], ['', [], []])
  await prepare(letter, { text: 0, document: 99 })
  assert.deepEqual([letter.files, letter.making], [[], 0])
  assert.equal(letterFor(letter, 'comment').document, false)
})

test('a customer without an address is not chosen, and an address alone is', () => {
  const letter = newLetter()
  chooseReceiver(letter, change, { ...BOB, email: '' })
  assert.deepEqual(letter.to, [])
  const typed = { id: 0, name: 'x@y.example', email: 'x@y.example' }
  chooseReceiver(letter, change, typed)
  chooseReceiver(letter, change, typed)
  assert.deepEqual(letter.to, [typed])
})
