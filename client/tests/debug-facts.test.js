// Unit tests of debug mode's facts: what a field's card tells (field-facts.js), what a record's table tells
// (record-facts.js), and that the two cards only draw what they are given, with values written as text.
import assert from 'node:assert/strict'
import { join } from 'node:path'
import { test } from 'node:test'
import { sourceOf } from './component.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { fieldFacts } = await import('../src/debug/field-facts.js')
const { matchingFacts, recordFacts } = await import('../src/debug/record-facts.js')
const { parseXml } = await import('../src/views/xml.js')

test('a plain char field tells its field, model and type, and a bare one has no empty rows', () => {
  const plain = { name: 'name', label: 'Name', type: 'char', required: false, readonly: false, sortable: true, searchable: true }
  assert.deepEqual(fieldFacts(plain, {}, 'res.partner'), [
    { key: 'name', label: 'Field', value: 'name' },
    { key: 'model', label: 'Model', value: 'res.partner' },
    { key: 'type', label: 'Type', value: 'char' },
  ])
  const bare = { name: 'code', type: 'char' }
  assert.deepEqual(fieldFacts(bare, {}, '').map((row) => row.key), ['name', 'type'])
  assert.equal(fieldFacts(bare, {}, '').every((row) => row.value !== ''), true)
  assert.deepEqual(fieldFacts({}, {}, ''), [])
  assert.deepEqual(fieldFacts(), [])
})

test('a many2one tells its widget and where its link leads, required says so and readonly false says nothing', () => {
  const partner = {
    name: 'partner_id',
    label: 'Customer',
    type: 'many2one',
    model: 'res.partner',
    on_delete: 'restrict',
    required: true,
    readonly: false,
    sortable: true,
    searchable: true,
    open: true,
    pictured: true,
  }
  assert.deepEqual(fieldFacts(partner, { widget: 'many2one_avatar_user' }, 'sale.order'), [
    { key: 'name', label: 'Field', value: 'partner_id' },
    { key: 'model', label: 'Model', value: 'sale.order' },
    { key: 'type', label: 'Type', value: 'many2one' },
    { key: 'widget', label: 'Widget', value: 'many2one_avatar_user' },
    { key: 'link', label: 'Links to', value: 'res.partner' },
    { key: 'required', label: 'Required', value: 'Yes' },
  ])
  const file = { name: 'image_1920', type: 'binary', model: 'ir.attachment', file: 'image' }
  assert.deepEqual(fieldFacts(file, {}, '').find((row) => row.key === 'widget'), { key: 'widget', label: 'Widget', value: 'image' })
  const tags = { name: 'tag_ids', type: 'many2many', model: 'res.partner' }
  assert.equal(fieldFacts(tags, {}, '').find((row) => row.key === 'widget').value, 'many2many_tags')
})

test('a selection tells every choice by value and label', () => {
  const state = {
    name: 'state',
    type: 'selection',
    selection: [
      { value: 'draft', label: 'Draft' },
      { value: 'sale', label: 'Confirmed' },
    ],
  }
  assert.deepEqual(fieldFacts(state, {}, '').find((row) => row.key === 'choices'), {
    key: 'choices',
    label: 'Choices',
    value: 'draft: Draft, sale: Confirmed',
  })
  const same = { name: 'kind', type: 'selection', selection: [{ value: 'draft', label: 'draft' }] }
  assert.equal(fieldFacts(same, {}, '').find((row) => row.key === 'choices').value, 'draft: draft')
  const unlabelled = { name: 'kind', type: 'selection', selection: [{ value: 'draft', label: '' }] }
  assert.equal(fieldFacts(unlabelled, {}, '').find((row) => row.key === 'choices').value, 'draft')
  const none = { name: 'kind', type: 'selection', selection: [] }
  assert.equal(fieldFacts(none, {}, '').some((row) => row.key === 'choices'), false)
})

test('computed, stored and related fields tell what they depend on and where they lead', () => {
  const total = { name: 'total_amount', type: 'float', computed: true, stored: true, readonly: true, depends: ['line_ids.price'], digits: 2 }
  assert.deepEqual(fieldFacts(total, {}, 'sale.order'), [
    { key: 'name', label: 'Field', value: 'total_amount' },
    { key: 'model', label: 'Model', value: 'sale.order' },
    { key: 'type', label: 'Type', value: 'float' },
    { key: 'readonly', label: 'Readonly', value: 'Yes' },
    { key: 'computed', label: 'Computed', value: 'Yes' },
    { key: 'stored', label: 'Stored', value: 'Yes' },
    { key: 'depends', label: 'Depends on', value: 'line_ids.price' },
    { key: 'digits', label: 'Digits', value: '2' },
  ])
  const email = { name: 'partner_email', type: 'char', computed: true, stored: false, readonly: true, depends: ['partner_id.email'], related: 'partner_id.email' }
  const emailRows = fieldFacts(email, {}, 'sale.order')
  assert.deepEqual(emailRows.map((row) => row.key), ['name', 'model', 'type', 'readonly', 'computed', 'stored', 'depends', 'related'])
  assert.equal(emailRows.find((row) => row.key === 'stored').value, 'No')
  assert.equal(emailRows.find((row) => row.key === 'related').value, 'partner_id.email')
  const noStored = fieldFacts({ name: 'total', type: 'float', computed: true }, {}, '')
  assert.equal(noStored.some((row) => row.key === 'stored'), false)
})

test('a field tells where it is kept, its size, its digits and every kind of default', () => {
  const vat = { name: 'vat', type: 'char', size: 32, kept_on: 'res.partner', default: 'none' }
  const rows = fieldFacts(vat, {}, 'res.partner.child')
  assert.deepEqual(rows.map((row) => row.key), ['name', 'model', 'type', 'kept_on', 'size', 'default'])
  assert.equal(rows.find((row) => row.key === 'kept_on').value, 'res.partner')
  assert.equal(rows.find((row) => row.key === 'size').value, '32')
  assert.equal(rows.find((row) => row.key === 'default').value, 'none')
  assert.equal(fieldFacts({ name: 'count', type: 'float', digits: 0 }, {}, '').find((row) => row.key === 'digits').value, '0')
  assert.equal(fieldFacts({ name: 'code', type: 'char', size: 0 }, {}, '').some((row) => row.key === 'size'), false)
  const defaultOf = (field, value) => fieldFacts({ ...field, default: value }, {}, '').find((row) => row.key === 'default')
  assert.equal(defaultOf({ name: 'x', type: 'char' }, 'Draft').value, 'Draft')
  assert.equal(defaultOf({ name: 'x', type: 'integer' }, 0).value, '0')
  assert.equal(defaultOf({ name: 'x', type: 'boolean' }, false).value, 'No')
  assert.equal(defaultOf({ name: 'x', type: 'char' }, '').value, '""')
  assert.equal(defaultOf({ name: 'x', type: 'char' }, null).value, 'null')
  assert.equal(defaultOf({ name: 'x', type: 'char' }, false).value, 'false')
  const chosen = { name: 'x', type: 'selection', selection: [{ value: 'sale', label: 'Confirmed' }] }
  assert.equal(defaultOf(chosen, 'sale').value, 'Confirmed')
  assert.equal(fieldFacts({ name: 'x', type: 'char' }, {}, '').some((row) => row.key === 'default'), false)
})

test('field facts come in their order and the view conditions are kept as written', () => {
  const everything = {
    name: 'state',
    type: 'selection',
    model: 'res.partner',
    selection: [{ value: 'draft', label: 'Draft' }],
    required: true,
    readonly: true,
    computed: true,
    stored: true,
    depends: ['line_ids.price', 'partner_id.email'],
    related: 'partner_id.state',
    kept_on: 'res.partner',
    size: 12,
    digits: 2,
    default: 'draft',
    apps: ['base', 'sale'],
  }
  const attrs = {
    widget: 'radio',
    invisible: "state == 'draft'",
    readonly: '1',
    required: 'parent_id != false',
    domain: "[('company_id', '=', 1)]",
    context: "{'default_state': 'draft'}",
    groups: 'base.group_user',
  }
  const rows = fieldFacts(everything, attrs, 'sale.order')
  assert.deepEqual(rows.map((row) => row.key), [
    'name',
    'model',
    'type',
    'widget',
    'link',
    'choices',
    'required',
    'readonly',
    'computed',
    'stored',
    'depends',
    'related',
    'kept_on',
    'size',
    'digits',
    'default',
    'view.invisible',
    'view.readonly',
    'view.required',
    'view.domain',
    'view.context',
    'view.groups',
    'apps',
  ])
  assert.equal(rows.find((row) => row.key === 'default').value, 'Draft')
  assert.equal(rows.find((row) => row.key === 'link').value, 'res.partner')
  assert.equal(rows.find((row) => row.key === 'depends').value, 'line_ids.price, partner_id.email')
  assert.deepEqual(rows.filter((row) => row.key.startsWith('view.')), [
    { key: 'view.invisible', label: 'Invisible', value: "state == 'draft'" },
    { key: 'view.readonly', label: 'Readonly in view', value: '1' },
    { key: 'view.required', label: 'Required in view', value: 'parent_id != false' },
    { key: 'view.domain', label: 'Domain', value: "[('company_id', '=', 1)]" },
    { key: 'view.context', label: 'Context', value: "{'default_state': 'draft'}" },
    { key: 'view.groups', label: 'Groups', value: 'base.group_user' },
  ])
  const subset = fieldFacts({ name: 'code', type: 'char' }, { invisible: "state == 'draft'", context: '' }, '')
  assert.deepEqual(subset.map((row) => row.key), ['name', 'type', 'view.invisible'])
  const node = parseXml('<field name="vat" invisible="state == \'draft\'" groups="base.group_user"/>')
  const fromNode = fieldFacts({ name: 'vat', type: 'char' }, node, '')
  assert.deepEqual(fromNode, fieldFacts({ name: 'vat', type: 'char' }, node.attrs, ''))
  assert.deepEqual(fromNode.map((row) => row.key), ['name', 'type', 'view.invisible', 'view.groups'])
})

test('apps are told when the server sent them and not said when it did not', () => {
  const sent = fieldFacts({ name: 'name', type: 'char', apps: ['base', 'contacts'] }, {}, '')
  assert.deepEqual(sent.at(-1), { key: 'apps', label: 'Apps', value: 'base, contacts' })
  assert.equal(fieldFacts({ name: 'name', type: 'char' }, {}, '').some((row) => row.key === 'apps'), false)
  assert.equal(fieldFacts({ name: 'name', type: 'char', apps: [] }, {}, '').some((row) => row.key === 'apps'), false) // no word that something is missing
})

test('record facts put the audit fields first and the rest by name, unknown fields shown without a type', () => {
  const fields = {
    id: { type: 'integer' },
    create_uid: { type: 'many2one', model: 'res.users' },
    create_date: { type: 'datetime' },
    write_uid: { type: 'many2one', model: 'res.users' },
    write_date: { type: 'datetime' },
    name: { type: 'char' },
    active: { type: 'boolean' },
    code: { type: 'char' },
    zeta: { type: 'char' },
    missing: { type: 'char' },
  }
  const record = {
    zeta: 'z',
    name: 'Ada',
    id: 7,
    write_date: '2026-12-17 08:00:00',
    create_uid: { id: 2, name: 'Admin' },
    create_date: '2026-12-16 08:00:00',
    write_uid: { id: 3, name: 'Maker' },
    active: true,
    code: 'A-1',
    extra: { note: 'x' },
  }
  const rows = recordFacts(record, fields)
  assert.deepEqual(rows.map((row) => row.name), ['id', 'create_uid', 'create_date', 'write_uid', 'write_date', 'active', 'code', 'extra', 'name', 'zeta'])
  assert.deepEqual(rows.slice(0, 5).map((row) => [row.name, row.type, row.value]), [
    ['id', 'integer', '7'],
    ['create_uid', 'many2one', 'res.users,2'],
    ['create_date', 'datetime', '"2026-12-16 08:00:00"'],
    ['write_uid', 'many2one', 'res.users,3'],
    ['write_date', 'datetime', '"2026-12-17 08:00:00"'],
  ])
  assert.deepEqual(rows.find((row) => row.name === 'extra'), { name: 'extra', type: '', value: '{"note":"x"}' })
  assert.equal(rows.some((row) => row.name === 'missing'), false)
  assert.deepEqual(recordFacts({}, fields), [])
  assert.deepEqual(recordFacts(null, fields), [])
  assert.deepEqual(recordFacts({ mystery: 'x', id: 1 }), [
    { name: 'id', type: '', value: '1' },
    { name: 'mystery', type: '', value: '"x"' },
  ])
})

test('false, zero, empty text, an empty list and null each read differently in a record', () => {
  const fields = {
    flag: { type: 'boolean' },
    count: { type: 'integer' },
    text: { type: 'char' },
    ids: { type: 'one2many', model: 'line.model' },
    gone: { type: 'char' },
    other_ids: { type: 'many2many', model: 'tag.model' },
    yes: { type: 'boolean' },
    one: { type: 'char' },
    word: { type: 'char' },
  }
  const record = { flag: false, count: 0, text: '', ids: [], gone: null, other_ids: [], yes: true, one: '1', word: 'false' }
  const rows = recordFacts(record, fields)
  const valueOf = (name) => rows.find((row) => row.name === name).value
  const empty = [valueOf('flag'), valueOf('count'), valueOf('text'), valueOf('ids'), valueOf('gone')]
  assert.deepEqual(empty, ['false', '0', '""', '[]', 'null'])
  assert.equal(new Set(empty).size, 5)
  assert.deepEqual([valueOf('other_ids'), valueOf('yes'), valueOf('one'), valueOf('word')], ['[]', 'true', '"1"', '"false"'])
})

test('a record link reads model,id, a list reads its ids and markup in a value stays text', () => {
  const fields = {
    partner_id: { type: 'many2one', model: 'res.partner' },
    ref: { type: 'reference' },
    ref_text: { type: 'reference' },
    tag_ids: { type: 'many2many', model: 'res.partner' },
    attachment_ids: { type: 'one2many', model: 'ir.attachment' },
    file_ids: { type: 'one2many', model: 'ir.attachment' },
    note: { type: 'char' },
    false_link: { type: 'many2one', model: 'res.partner' },
    gone_ref: { type: 'reference' },
  }
  const record = {
    id: 3,
    partner_id: { id: 7, name: 'Ada' },
    ref: { model: 'account.move', id: 9, name: 'INV/001' },
    ref_text: 'res.partner,4',
    tag_ids: [{ id: 7, name: 'Ada' }, 8],
    attachment_ids: [4, 5],
    file_ids: [{ id: 11, name: 'a.pdf', kind: 'file' }],
    note: '<b>bold</b>',
    false_link: false,
    gone_ref: null,
  }
  const rows = recordFacts(record, fields)
  const valueOf = (name) => rows.find((row) => row.name === name).value
  assert.equal(valueOf('id'), '3')
  assert.equal(valueOf('partner_id'), 'res.partner,7')
  assert.equal(valueOf('ref'), 'account.move,9')
  assert.equal(valueOf('ref_text'), 'res.partner,4')
  assert.equal(valueOf('tag_ids'), '[7,8]')
  assert.equal(valueOf('attachment_ids'), '[4,5]')
  assert.equal(valueOf('file_ids'), '[11]')
  assert.equal(valueOf('note'), '"<b>bold</b>"')
  assert.equal(valueOf('false_link'), 'false')
  assert.equal(valueOf('gone_ref'), 'null')
})

test('matching facts searches names and values in any case and keeps them all when nothing was typed', () => {
  const rows = recordFacts(
    { id: 1, name: 'Ada Lovelace', note: '<b>Hi</b>', partner_id: { id: 7, name: 'Ada' }, state: 'draft' },
    {
      id: { type: 'integer' },
      name: { type: 'char' },
      note: { type: 'char' },
      partner_id: { type: 'many2one', model: 'res.partner' },
      state: { type: 'char' },
    },
  )
  assert.equal(matchingFacts(rows, ''), rows)
  assert.equal(matchingFacts(rows, '   '), rows)
  assert.deepEqual(matchingFacts(rows, '  ADA  ').map((row) => row.name), ['name'])
  assert.deepEqual(matchingFacts(rows, 'PARTNER,7').map((row) => row.name), ['partner_id'])
  assert.deepEqual(matchingFacts(rows, '<b>').map((row) => row.name), ['note'])
  assert.deepEqual(matchingFacts(rows, 'part').map((row) => row.name), ['partner_id'])
  assert.deepEqual(matchingFacts(rows, 'integer'), [])
  assert.deepEqual(matchingFacts(rows, 'zzz'), [])
  assert.deepEqual(matchingFacts([], 'a'), [])
})

test('the two debug cards draw only what they are given, and values as text', () => {
  const folder = join(import.meta.dirname, '..', 'src', 'debug')
  const cards = {
    FieldFacts: sourceOf(join(folder, 'FieldFacts.vue')),
    RecordFacts: sourceOf(join(folder, 'RecordFacts.vue')),
  }
  for (const [name, source] of Object.entries(cards)) {
    assert.doesNotMatch(source, /\bv-html\b|\binnerHTML\b/u, `${name} writes values as text`)
    assert.doesNotMatch(source, /\bfetch\s*\(|\bapi\.|\bstore\./u, `${name} asks nothing of the server`)
    assert.match(source, /\{\{\s*row\.value\s*\}\}/u, `${name} draws a fact's value with interpolation`)
  }
  const importsOf = (source) => [...source.matchAll(/^import .* from '([^']+)'$/gmu)].map((found) => found[1])
  assert.deepEqual(importsOf(cards.FieldFacts), ['vue', './field-facts.js'])
  assert.deepEqual(importsOf(cards.RecordFacts), ['vue', './record-facts.js', '../shared/texts.js'])
  assert.match(cards.RecordFacts, /navigator\.clipboard\.writeText\(row\.value\)/u)
  assert.match(cards.RecordFacts, /t\('Search\.\.\.'\)/u)
  assert.match(cards.RecordFacts, /t\('Copy \{0\}', row\.name\)/u)
})
