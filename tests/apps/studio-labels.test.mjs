// Tests sheets of labels and the paper of the company in Studio's editor (apps/studio/editor/src/screens/labels.js, companypaper.js, and
// kit/pair.js): what has room on a label, what a new sheet asks of the server, and two drafts that are undone and published as one. Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/studio-labels.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'

import { passTurns } from '../../client/tests/waiting.js'
import { beginWorld, exchange, loadScreens, server } from './studio-world.mjs'

beforeEach(beginWorld)

const editorPart = (name) => import(new URL(`../../apps/studio/editor/src/${name}`, import.meta.url).href)

test('a label is as large as its sheet leaves it, and what has no room is told of', async () => {
  const loaded = await loadScreens()
  const { labelSheet, usualPaper } = await editorPart('screens/sheet.js')
  const { layOut } = await editorPart('screens/labels.js')
  const { partsOf } = await editorPart('screens/paper.js')
  const local = usualPaper({ paper_format: 'local' })
  assert.deepEqual(local, { sides: [210, 297], isKnown: false })
  const sheet = labelSheet({ labels: '4x7' }, local.sides)
  assert.deepEqual([sheet.wide, sheet.high, sheet.isRoll], [51, 269 / 7, false])
  const roll = labelSheet({ labels: '1x1', paper: '57x32' }, local.sides)
  assert.deepEqual([roll.wide, roll.high, roll.isRoll], [57, 32, true])
  assert.equal(labelSheet({ paper: '57x32' }, local.sides), null)
  const arch = loaded.parseXml('<document string="Tag" labels="4x12"><title><field name="name"/></title><p>One</p><p>Two</p><p>Three</p><p>Four</p><p>Five</p><p>Six</p><p>Seven</p><p>Eight</p></document>')
  const fields = { name: { name: 'name', type: 'char', label: 'Name' } }
  const drawn = partsOf(arch, { values: { name: 'Bolt' }, linked: {}, lines: {}, names: {}, kept: new Map(), company: {}, addressee: [] }, fields)
  const { rows, off } = layOut(drawn, labelSheet({ labels: '4x12' }, local.sides), { isFilled: true, measure: (text, size) => text.length * size * 0.5 })
  assert.deepEqual([rows[0].kind, rows[0].pieces.map((piece) => piece.text)], ['title', ['Bolt']])
  assert.deepEqual([rows.slice(1).flatMap((row) => row.lines), off.map((one) => one.name)], [['One', 'Two', 'Three', 'Four', 'Five', 'Six'], ['Seven', 'Eight']])
  assert.equal(off[0].why, 'No room for this')
})

// A draft as far as two of them side by side can tell (draft.js). `publishes`: what publishing it does.
const pretendedDraft = (content, publishes = async () => true) => {
  const draft = { ready: true, changed: true, content, done: [], undone: [], history: [], publish: publishes }
  const step = (from, to) => () => {
    draft[to].push(draft.content)
    draft.content = draft[from].pop()
  }
  return Object.assign(draft, {
    change(next) {
      draft.done.push(draft.content)
      draft.content = next
    },
    undo: step('done', 'undone'),
    redo: step('undone', 'done'),
  })
}
const SAYS = { main: () => 'This document', beside: () => 'Paper', refused: (why) => `The paper was not published: ${why}`, half: (why) => `Only the paper is published: ${why}` }

test('two drafts are undone in the order things were done, whichever they were done to', async () => {
  await loadScreens()
  const { sideBySide } = await editorPart('kit/pair.js')
  const [main, beside] = [pretendedDraft('a'), pretendedDraft('1')]
  const both = sideBySide(main, beside, SAYS)
  const now = () => [main.content, beside.content]
  main.change('b')
  beside.change('2')
  main.change('c')
  const seen = []
  for (const work of ['undo', 'undo', 'redo', 'undo', 'undo']) {
    both[work]()
    seen.push(now().join(''))
  }
  assert.deepEqual(seen, ['b2', 'b1', 'b2', 'b1', 'a1'])
  both.undo()
  assert.deepEqual(now(), ['a', '1'])
})

test('the paper is published first, and the document is not where the paper was refused', async () => {
  await loadScreens()
  const { sideBySide } = await editorPart('kit/pair.js')
  const { state } = await import('@client/shared/store.js')
  const order = []
  const works = (name) => async () => Boolean(order.push(name))
  const refuses = (name) => async () => {
    order.push(name)
    state.message = { text: 'not now' }
    return false
  }
  const published = async (main, beside) => {
    order.length = 0
    globalThis.said = []
    state.message = null
    const done = await sideBySide(pretendedDraft('a', main('document')), pretendedDraft('1', beside('paper')), SAYS).publish('')
    return [done, [...order], [...globalThis.said]]
  }
  assert.deepEqual(await published(works, works), [true, ['paper', 'document'], []])
  assert.deepEqual(await published(works, refuses), [false, ['paper'], ['The paper was not published: not now']])
  assert.deepEqual(await published(refuses, works), [false, ['paper', 'document'], ['Only the paper is published: not now']])
})

test('a paper has two sides only where the size is an own one, and a pale colour is hard to read', async () => {
  await loadScreens()
  const { hasOtherSize, isHardToRead, withPaper } = await editorPart('screens/companypaper.js')
  const A4 = { look: 'light', format: 'a4', tagline: '' }
  const own = withPaper(A4, 'format', 'custom', [210, 297])
  assert.deepEqual(own, { look: 'light', format: 'custom', tagline: '', width: 210, height: 297 })
  assert.equal(hasOtherSize(own, A4), true)
  assert.deepEqual(withPaper(own, 'format', 'a4', [210, 297]), A4)
  assert.equal(withPaper(A4, 'tagline', 'One\nTwo\nThree', []).tagline, 'One\nTwo')
  assert.deepEqual(['#1f4e79', '#767676', '#ffff00', '#ffffff'].map(isHardToRead), [false, false, true, true])
})

test('the sheet shows the company as its paper is arranged, and a new sheet of labels is asked for with its numbers', async () => {
  const loaded = await loadScreens()
  exchange.forgetFields()
  const PAPER = { look: 'light', primary: '#1f4e79', secondary: '#6b788c', font: 'sans', format: 'a4', tagline: '', footer: '' }
  const COMPANY = { id: 5, name: 'Mill', report_look: 'light', primary_color: '#1f4e79' }
  Object.assign(server, {
    shown: { name: { name: 'name', type: 'char', label: 'Name' }, company_id: { name: 'company_id', type: 'many2one', model: 'res.company', label: 'Company' } },
    fields: { 'res.company': [{ name: 'name', type: 'char' }, { name: 'primary_color', type: 'char' }], 'res.partner': [] },
    told: (model, action) => {
      const record = model === 'res.company' ? COMPANY : { id: 7, name: 'Bolt', company_id: { id: 5, name: 'Mill' } }
      return action === 'count' ? { count: 1 } : { records: [record] }
    },
  })
  const answered = (content) => JSON.stringify({ published: 1, content, draft: null, history: [], state: '', unsure: '' })
  Object.assign(server.methods, {
    work_on: (thing) => answered(thing === 5 ? PAPER : []),
    look: () => '<document string="Tag" labels="4x7"><title><field name="name"/></title></document>',
    roles: () => '[]',
    after: () => '{"roles": {}, "views": []}',
    printed_documents: () => JSON.stringify([{ view: 12, name: 'Tag', own: false, published: true, offered: true, model: 'res.partner', labels: '4x7' }]),
    make_printed_document: () => 31,
  })
  const screen = loaded.side()
  await screen.open('47.paper.12')
  await passTurns(60)
  assert.deepEqual([screen.papers.company.name, screen.papers.isOpen, screen.drafts.histories], ['Mill', false, null])
  await screen.papers.open()
  assert.deepEqual([screen.papers.isOpen, screen.drafts.changed], [true, false])
  screen.papers.set('primary', '#aa0000')
  assert.deepEqual([screen.papers.shown.primary_color, screen.papers.company.primary_color, screen.drafts.changed, screen.draft.changed], ['#aa0000', '#1f4e79', true, false])
  assert.deepEqual(screen.sentenceParts(), [{ label: 'Paper of Mill', sentences: ['The main colour is #aa0000'] }])
  screen.drafts.undo()
  assert.deepEqual([screen.drafts.changed, screen.sentenceParts()], [false, null])
  globalThis.location = { hash: '' }
  await screen.documents.make('Tags', { across: 4, down: 12 })
  assert.deepEqual(server.asked.at(-1), ['make_printed_document', ['res.partner', 'Tags', '{"across":4,"down":12}']])
  delete globalThis.location
})
