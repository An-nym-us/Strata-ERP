// Unit tests of what the client works out by itself, without a browser or a server:
// view XML, Python expressions, search conditions, how values read and are sent back.
import assert from 'node:assert/strict'
import { test } from 'node:test'

import { computed, reactive } from 'vue'

import { and, or, single, textSearch } from '../src/shared/domain.js'
import { formatValue, sameValue, toServer } from '../src/shared/format.js'
import { broughtBy, levelOf, roleLines, withLevel, withRole } from '../src/people/roles.js'
import { evaluate, holds } from '../src/views/pyexpr.js'
import { alwaysThere, columnsInUse, domainOf, fieldNames, firstOrder, linkOptions, listColumns, offered, offeredBy, placeholderField, readNames, searchParts } from '../src/views/views.js'
import { findAll, parseXml } from '../src/views/xml.js'

test('a view is read into a tree', () => {
  const form = parseXml(
    `<?xml version="1.0"?><!-- a comment --><form string="Sales &amp; more"><sheet><group name="main">` +
      `<field name="name" placeholder="e.g. &quot;S001&quot;"/><field name='partner_id'/></group>` +
      `<notebook><page string="Lines"><field name="line_ids"><list editable="bottom"><field name="price"/></list></field></page></notebook>` +
      `<p>Thanks &lt;all&gt;</p></sheet></form>`,
  )
  assert.equal(form.tag, 'form')
  assert.equal(form.attrs.string, 'Sales & more')
  const [group] = form.children[0].children
  assert.deepEqual(group.attrs, { name: 'main' })
  assert.equal(group.children[0].attrs.placeholder, 'e.g. "S001"')
  assert.equal(group.children[1].attrs.name, 'partner_id')
  assert.deepEqual(form.children[0].children[2], { tag: 'p', attrs: {}, children: [{ text: 'Thanks <all>' }] })
  // The fields of the form itself, not those of the lines inside it.
  assert.deepEqual(
    findAll(form, 'field', ['field']).map((node) => node.attrs.name),
    ['name', 'partner_id', 'line_ids'],
  )
  assert.equal(findAll(form, 'field').length, 4)
})

test('XML that is not well-formed is refused with a reason', () => {
  assert.throws(() => parseXml('<form><group></form>'), /closes nothing/u)
  assert.throws(() => parseXml('<form><group>'), /never closed/u)
  assert.throws(() => parseXml('<a/><b/>'), /one outermost element/u)
})

test('the expressions views use to show and hide things', () => {
  const order = { state: 'draft', amount: 120.5, active: true, partner_id: { id: 7, name: 'Ada' }, tag_ids: [], note: false, kind: 'company' }
  assert.equal(evaluate("state != 'draft'", order), false)
  assert.equal(evaluate("state == 'draft' and amount > 100", order), true)
  assert.equal(evaluate('not active or amount >= 200', order), false)
  assert.equal(evaluate("kind in ('company', 'reseller')", order), true)
  assert.equal(evaluate("state not in ['sale', 'done']", order), true)
  assert.equal(evaluate('partner_id == 7', order), true) // a many2one counts as its id
  assert.equal(evaluate('not partner_id', { partner_id: null }), true)
  assert.equal(evaluate('not tag_ids', order), true) // an empty list is false
  assert.equal(evaluate('note == False', order), true)
  assert.equal(evaluate("(state == 'sale' or amount < 200) and active", order), true)
  assert.equal(evaluate('1'), 1)
  assert.equal(evaluate('True'), true)
  assert.equal(evaluate('missing', order), null)
  assert.equal(evaluate('partner.id', { partner: { id: 3 } }), 3)
  assert.equal(holds("state != 'draft'", order), false)
  assert.equal(holds('1', order), true)
  assert.equal(holds('0', order), false)
  assert.equal(holds(undefined, order), false)
  assert.equal(holds('this is (not python', order), false) // what cannot be read hides nothing
})

test('a condition worked out before the record was read is worked out again when its fields come, and when one goes', () => {
  const form = reactive({ values: {} })
  const hidden = computed(() => holds("state != 'draft'", form.values))
  const inside = computed(() => evaluate("context.get('kind')", form.values))
  const now = () => [hidden.value, inside.value]
  assert.deepEqual(now(), [true, null])
  Object.assign(form.values, { state: 'draft', context: { kind: 'a' } })
  assert.deepEqual(now(), [false, 'a'], 'a main button such as Confirm shows once the record is there')
  delete form.values.state
  assert.deepEqual(now(), [true, 'a'])
})

test('conditions are joined the way the server reads them', () => {
  const draft = [['state', '=', 'draft']]
  const big = [
    ['amount', '>', 100],
    ['active', '=', true],
  ]
  assert.deepEqual(and(draft, [], big), [...draft, ...big])
  assert.deepEqual(single(big), ['&', ...big])
  assert.deepEqual(single(['|', ['a', '=', 1], ['b', '=', 2], ['c', '=', 3]]), ['&', '|', ['a', '=', 1], ['b', '=', 2], ['c', '=', 3]])
  assert.deepEqual(single(['!', ['a', '=', 1]]), ['!', ['a', '=', 1]])
  assert.deepEqual(or(draft, big), ['|', ...draft, '&', ...big])
  assert.deepEqual(or(draft), draft)
  assert.deepEqual(or(), [])
  assert.deepEqual(textSearch(' ada ', ['name', 'email']), ['|', ['name', 'ilike', 'ada'], ['email', 'ilike', 'ada']])
  assert.deepEqual(textSearch('  ', ['name']), [])
})

test('values read well and go back as the server takes them', () => {
  const state = { type: 'selection', selection: [{ value: 'draft', label: 'Draft' }] }
  assert.equal(formatValue('draft', state), 'Draft')
  assert.equal(formatValue({ id: 3, name: 'Ada' }, { type: 'many2one' }), 'Ada')
  assert.equal(formatValue(null, { type: 'char' }), '')
  // A number kept to four places shows those that say something, and two at the least; money always shows its own.
  const fine = { type: 'float', digits: 4 }
  assert.deepEqual([5, 0.125, 0.12345, 0, -1.5, 0.00001].map((value) => formatValue(value, fine)), ['5.00', '0.125', '0.1235', '0.00', '-1.50', '0.00'])
  assert.deepEqual([formatValue(5, { type: 'float' }), formatValue(5, { type: 'float', digits: 0 }), formatValue(5, { type: 'float', digits: 1 })], ['5.00', '5', '5.0'])
  assert.equal(formatValue(5, { type: 'monetary', digits: 3 }), '5.000')
  assert.equal(formatValue(false, { type: 'boolean' }), 'No')
  assert.equal(formatValue([1, 2], { type: 'many2many' }), '2 records')
  assert.equal(toServer({ id: 3, name: 'Ada' }, { type: 'many2one' }), 3)
  assert.equal(toServer('', { type: 'char' }), null)
  assert.equal(toServer('12.5', { type: 'float' }), 12.5)
  assert.equal(toServer('', { type: 'integer' }), null)
  assert.ok(sameValue({ id: 3, name: 'Ada' }, { id: 3, name: 'Ada L.' }, { type: 'many2one' }))
  assert.ok(sameValue('', null, { type: 'char' }))
  // a link to a record of any kind
  const about = { model: 'res.partner', id: 3, name: 'Ada' }
  const kind = { type: 'reference' }
  assert.equal(formatValue(about, kind), 'Ada')
  assert.equal(formatValue({ ...about, name: '' }, kind), '#3')
  assert.equal(toServer(about, kind), 'res.partner,3')
  assert.equal(toServer(null, kind), null)
  assert.ok(sameValue(about, 'res.partner,3', kind) && sameValue(undefined, null, kind) && !sameValue(about, { ...about, model: 'res.users' }, kind))
  assert.ok(holds("about == 'res.partner,3'", { about }) && !holds('about == 3', { about }))
  assert.ok(!sameValue([1, 2], [2, 1], { type: 'many2many' }))
})

test('what a list and a search panel take from their views', () => {
  const fields = {
    name: { name: 'name', type: 'char', label: 'Reference', searchable: true, sortable: true },
    partner_id: { name: 'partner_id', type: 'many2one', label: 'Customer', model: 'res.partner', searchable: true, sortable: true },
    total: { name: 'total', type: 'float', label: 'Total', searchable: true, sortable: true },
    secret: { name: 'secret', type: 'char', label: 'Secret', searchable: true, sortable: true },
  }
  const list = parseXml(
    `<list editable="bottom"><field name="name"/><field name="partner_id" string="Who"/><field name="secret" column_invisible="1"/><field name="total" sum="Sum"/></list>`,
  )
  const columns = listColumns(list, fields)
  assert.deepEqual(
    columns.map((column) => [column.name, column.label, column.sum]),
    [
      ['name', 'Reference', undefined],
      ['partner_id', 'Who', undefined],
      ['total', 'Total', 'Sum'],
    ],
  )
  const measured = listColumns(parseXml('<list><field name="name" width="120px"/><field name="total" width="80" avg="Mean"/><field name="secret"/></list>'), fields)
  assert.deepEqual(measured.map((column) => [column.width, column.avg]), [[120, undefined], [80, 'Mean'], [0, undefined]])
  const lines = parseXml(`<list><field name="name"/><field name="total" column_invisible="parent.state != 'done'"/></list>`)
  assert.deepEqual(listColumns(lines, fields, { parent: { state: 'done' } }).map((column) => column.name), ['name', 'total'])
  assert.deepEqual(listColumns(lines, fields, { parent: { state: 'draft' } }).map((column) => column.name), ['name'])
  assert.deepEqual(fieldNames(list), ['name', 'partner_id', 'secret', 'total'])
  // What a condition names is asked for though no field of the view shows it, and what a list inside asks of its record.
  const asking = parseXml(
    `<form><button name="go" invisible="state != 'draft' or total &gt; 3"/><field name="line_ids" context="{'house': house_id, 'state': 'x'}">` +
      `<list decoration-danger="late"><field name="name" readonly="parent.locked and done"/></list></field><p readonly="it's unreadable"/></form>`,
  )
  assert.deepEqual(fieldNames(asking), ['line_ids', 'state', 'total', 'house_id', 'locked'])
  // What a field's model lets be chosen counts where the view says nothing of it, and what that names is asked for as well.
  const choosing = parseXml('<form><field name="uom_id"/><field name="place_id" domain="[(\'house\', \'=\', house_id)]"/></form>')
  const chosen = { uom_id: { domain: "[('kind', '=', kind_id)]" }, place_id: { domain: "[('id', '=', other_id)]" } }
  assert.deepEqual(fieldNames(choosing, chosen), ['uom_id', 'place_id', 'kind_id', 'house_id'])
  assert.deepEqual([domainOf({}, chosen.uom_id), domainOf({ domain: '[]' }, chosen.uom_id), domainOf({}, null)], ["[('kind', '=', kind_id)]", '[]', ''])
  // What a view asks beside it holds as well, whichever of the two has an "or" in it.
  const limited = { domain: "['|', ('kind', '=', kind_id), ('kind', '=', False)]", and_domain: "[('active', '=', True)]" }
  assert.deepEqual(offeredBy(limited, null, { kind_id: 4 }), ['|', ['kind', '=', 4], ['kind', '=', false], ['active', '=', true]])
  assert.deepEqual(offeredBy({ and_domain: "[('active', '=', True)]" }, chosen.uom_id, { kind_id: 5 }), [['kind', '=', 5], ['active', '=', true]])
  assert.deepEqual([offeredBy({ and_domain: "[('a', '=', 1)]" }, null, {}), offeredBy({ domain: "[('a', '=', 1)]" }, null, {}), offeredBy({}, null, {})], [[['a', '=', 1]], [['a', '=', 1]], []])
  const marked = parseXml(`<list decoration-muted="secret"><field name="name" decoration-danger="total &lt; 0"/><field name="partner_id" invisible="1"/></list>`)
  assert.deepEqual(readNames(marked, listColumns(marked, fields), fields), ['name', 'secret', 'total'])
  const search = parseXml(
    `<search><field name="name"/><field name="partner_id"/><field name="total"/>` +
      `<filter name="draft" string="Draft" domain="[('state', '=', 'draft')]" domain-json="[[&quot;state&quot;,&quot;=&quot;,&quot;draft&quot;]]"/>` +
      `<filter name="mine" string="Mine" domain="[('user_id', '=', uid)]"/>` +
      `<filter name="by_who" string="Customer" context="{'group_by': 'partner_id'}" context-json="{&quot;group_by&quot;:&quot;partner_id&quot;}"/></search>`,
  )
  const parts = searchParts(search, fields)
  assert.deepEqual(parts.textFields, ['name']) // texts, not the numbers and links behind them
  const typed = (inside) => searchParts(parseXml(`<search>${inside}</search>`), fields).textFields
  assert.deepEqual(typed('<field name="partner_id"/><field name="name"/>'), ['partner_id', 'name']) // the link the view names first is searched by its name
  assert.deepEqual(typed('<field name="total"/><field name="partner_id"/>'), []) // neither a number nor a link behind it
  assert.deepEqual(parts.filters, [{ name: 'draft', label: 'Draft', domain: [['state', '=', 'draft']], set: 0 }])
  assert.deepEqual(parts.groups, [{ name: 'by_who', label: 'Customer', field: 'partner_id', by: '' }])
})

test('motion: a deeper screen comes from the right, a shallower one from the left', async () => {
  const { depthOf, slideOf } = await import('../src/shared/motion.js')
  const home = { name: 'home', params: {} }
  const list = { name: 'action', params: { action: '3' } }
  const record = { name: 'action', params: { action: '3', trail: ['7'] } }
  const linked = { name: 'action', params: { action: '3', trail: ['7', 'm', 'res.partner', '4'] } }
  assert.deepEqual([depthOf(home), depthOf(list), depthOf(record), depthOf(linked), depthOf(undefined)], [0, 1, 2, 3, 0])
  assert.equal(slideOf(record, linked), 'forward')
  assert.equal(slideOf(linked, record), 'back')
  assert.equal(slideOf(linked, list), 'back')
  assert.equal(slideOf(home, list), 'forward')
  assert.equal(slideOf(list, record), 'forward')
  assert.equal(slideOf(record, list), 'back')
  assert.equal(slideOf(list, home), 'back')
  assert.equal(slideOf(list, { name: 'action', params: { action: '4' } }), 'same')
  assert.equal(slideOf(record, { name: 'action', params: { action: '3', trail: ['new'] } }), 'same')
})

test('motion: items start a little apart, and a long list does not keep anyone waiting', async () => {
  const { staggerOf } = await import('../src/shared/motion.js')
  assert.deepEqual([staggerOf(0), staggerOf(1), staggerOf(2)], [0, 28, 56])
  assert.equal(staggerOf(500), staggerOf(12))
  assert.ok(staggerOf(500) <= 400)
  assert.equal(staggerOf(-3), 0)
})

test('motion: a count starts at the old number, ends exactly at the new one and never shows more decimals than the field', async () => {
  const { countAt } = await import('../src/shared/motion.js')
  assert.equal(countAt(10, 250, 0), 10)
  assert.equal(countAt(10, 250, 1), 250)
  assert.equal(countAt(10, 250, 7), 250)
  assert.equal(countAt(0, 0.1 + 0.2, 1, 2), 0.1 + 0.2) // the end is the value itself, not a rounding of it
  let last = 10
  for (let part = 0; part <= 1; part += 0.05) {
    const now = countAt(10, 250, part)
    assert.ok(Number.isInteger(now) && now >= last && now <= 250)
    last = now
  }
  assert.ok(countAt(0, 100, 0.5) > 50) // quick at first, settling at the end
  assert.equal(String(countAt(0, 9.99, 0.37, 2)).split('.')[1]?.length <= 2, true)
  assert.equal(countAt(500, 20, 0.5) < 500 && countAt(500, 20, 0.5) > 20, true) // it counts down too
})

test('motion: a place counts on from the number last drawn there, and only the latest places are kept', async () => {
  const { recall, remember } = await import('../src/shared/motion.js')
  assert.equal(recall('sale.order/5/total_amount'), 0)
  remember('sale.order/5/total_amount', 1074)
  assert.equal(recall('sale.order/5/total_amount'), 1074)
  remember('', 9)
  assert.equal(recall(''), 0) // no place, nothing remembered
  for (let at = 0; at < 400; at += 1) {
    remember(`p${at}`, at)
  }
  assert.equal(recall('sale.order/5/total_amount'), 0) // the oldest went
  assert.equal(recall('p399'), 399)
  remember('p150', 7) // drawn again: it is among the newest now
  for (let at = 400; at < 650; at += 1) {
    remember(`q${at}`, at)
  }
  assert.equal(recall('p150'), 7)
})

// The roles a database could have: two apps with levels, one role under no heading that the
// levels are built on, and one more that is ticked by itself.
const ROLES = [
  { id: 1, name: 'Internal User', privilege_id: null, sequence: 0, implied_ids: [] },
  { id: 2, name: 'Access Rights', privilege_id: { id: 9, name: 'Administration' }, sequence: 10, implied_ids: [1] },
  { id: 3, name: 'Settings', privilege_id: { id: 9, name: 'Administration' }, sequence: 20, implied_ids: [2] },
  { id: 4, name: 'Contact Creation', privilege_id: null, sequence: 0, implied_ids: [1] },
  { id: 7, name: 'Administrator', privilege_id: { id: 8, name: 'Sales' }, sequence: 30, implied_ids: [6] },
  { id: 5, name: 'User: Own Documents Only', privilege_id: { id: 8, name: 'Sales' }, sequence: 10, implied_ids: [1] },
  { id: 6, name: 'User: All Documents', privilege_id: { id: 8, name: 'Sales' }, sequence: 20, implied_ids: [5] },
]
const HEADINGS = [
  { id: 9, name: 'Administration', sequence: 900 },
  { id: 8, name: 'Sales', sequence: 20 },
  { id: 3, name: 'Nothing under it', sequence: 1 },
]

test('roles: one line per heading with its levels from the lowest up, and the roles under no heading apart', () => {
  const { lines, loose } = roleLines(ROLES, HEADINGS)
  assert.deepEqual(lines.map((line) => line.name), ['Sales', 'Administration']) // a heading with no role has no line
  assert.deepEqual(lines[0].levels.map((role) => role.id), [5, 6, 7])
  assert.deepEqual(lines[1].levels.map((role) => role.id), [2, 3])
  assert.deepEqual(loose.map((role) => role.name), ['Contact Creation', 'Internal User'])
  // A role whose heading the server did not send is not lost: it can still be ticked.
  assert.deepEqual(roleLines(ROLES, [HEADINGS[1]]).loose.map((role) => role.id), [2, 4, 1, 3])
})

test('roles: choosing a level leaves no other level of that app, and none takes them all away', () => {
  const [sales] = roleLines(ROLES, HEADINGS).lines
  assert.equal(levelOf(sales, [4]), 0)
  assert.equal(levelOf(sales, [5, 4]), 5)
  assert.equal(levelOf(sales, [5, 7]), 7) // two were held (an older database): the highest shows
  assert.deepEqual(withLevel(sales, [4, 5, 7, 2], 6), [4, 2, 6])
  assert.deepEqual(withLevel(sales, [4, 6], 0), [4])
  assert.deepEqual(withLevel(sales, [], 5), [5])
  assert.deepEqual(withRole([5], 4, true), [5, 4])
  assert.deepEqual(withRole([5, 4], 4, true), [5, 4]) // ticked twice is held once
  assert.deepEqual(withRole([5, 4], 4, false), [5])
})

test('roles: a role that comes with a held one says which brings it, and a held role is not one of them', () => {
  const brought = broughtBy(ROLES, [7])
  assert.deepEqual([...brought.keys()].sort(), [1, 5, 6])
  assert.equal(brought.get(1).id, 7)
  assert.equal(broughtBy(ROLES, [7, 5]).has(5), false)
  assert.equal(broughtBy(ROLES, []).size, 0)
  assert.equal(broughtBy(ROLES, [99]).size, 0) // a role the list does not have brings nothing
  // Roles built on each other in a ring (the server refuses them) do not hang the screen.
  const ring = [
    { id: 1, name: 'a', implied_ids: [2] },
    { id: 2, name: 'b', implied_ids: [1] },
  ]
  assert.deepEqual([...broughtBy(ring, [1]).keys()], [2])
})

test('a view offers no more than the user may do, and can leave out making, copying, changing and deleting', () => {
  const all = { create: true, write: true, unlink: true }
  const everything = { ...all, duplicate: true }
  assert.deepEqual(offered(parseXml('<list/>'), all), everything)
  assert.deepEqual(offered(parseXml('<list create="0" delete="false"/>'), all), { create: false, duplicate: false, write: true, unlink: false })
  assert.deepEqual(offered(parseXml('<form edit="False"/>'), all), { ...everything, write: false })
  assert.deepEqual(offered(parseXml('<form duplicate="0"/>'), all), { ...everything, duplicate: false })
  assert.deepEqual(offered(parseXml('<list duplicate="1"/>'), all), everything)
  assert.deepEqual(offered(parseXml('<form create="1" duplicate="1" delete="1"/>'), { create: false, write: true, unlink: false }), { create: false, duplicate: false, write: true, unlink: false })
  assert.deepEqual(offered(null, all), everything)
})

test('what a view says of a link: whether it opens, and how many letters are typed before it is searched', () => {
  const link = (options) => linkOptions({ options })
  assert.deepEqual(link(undefined), { opens: true, letters: 0 })
  assert.deepEqual(link("{'no_open': True, 'search_threshold': 3}"), { opens: false, letters: 3 })
  assert.deepEqual(link("{'no_open': False, 'no_create': True}"), { opens: true, letters: 0 })
  assert.deepEqual(link('{'), { opens: true, letters: 0 }) // a view that was kept before it was checked
})

test('the order a list has at first is written as its headings write theirs', () => {
  const order = (said) => firstOrder(parseXml(`<list ${said}/>`))
  assert.deepEqual(['', 'default_order="name"', 'default_order="date DESC,  name asc , id"'].map(order), ['', 'name', 'date desc, name, id'])
  assert.equal(firstOrder(null), '')
})

test('the windows a list leads to from above its records are the buttons its header marks as always there', () => {
  const names = (xml) => alwaysThere(parseXml(xml)).map(({ attrs }) => attrs.name)
  const button = (name, said) => `<button name="${name}" ${said}/>`
  assert.deepEqual(names(`<list><header>${button('7', 'type="action" display="always"')}${button('merge', 'type="object"')}${button('8', 'type="action"')}${button('x', 'type="object" display="always"')}</header><field name="a"/></list>`), ['7'])
  assert.deepEqual([names('<kanban><card/></kanban>'), names('<list><header/></list>'), alwaysThere(null), alwaysThere(undefined)], [[], [], [], []])
})

test('a column whose cell is empty in every line is left out, and comes with the first line that shows it', () => {
  const list = parseXml('<list><field name="a"/><field name="day" invisible="not dated"/></list>')
  const columns = listColumns(list, { a: { name: 'a', label: 'A' }, day: { name: 'day', label: 'Day' } })
  const names = (rows) => columnsInUse(columns, rows).map((column) => column.name)
  assert.deepEqual([names([{ dated: false }, { dated: false }]), names([{ dated: false }, { dated: true }]), names([])], [['a'], ['a', 'day'], ['a', 'day']])
})

test('the field whose text stands in grey in another is read with the record', () => {
  const form = parseXml(`<form><field name="ref" options="{'placeholder_field': 'code'}"/><field name="note" options="{'no_open': True}"/></form>`)
  assert.deepEqual(fieldNames(form), ['ref', 'note', 'code'])
  assert.deepEqual(form.children.map((node) => placeholderField(node.attrs)), ['code', ''])
})

test('a document field is the same when it says the same', () => {
  const field = { type: 'json' }
  assert.equal(sameValue({ models: [{ read: true }], rest: false }, JSON.parse('{"models":[{"read":true}],"rest":false}'), field), true)
  assert.equal(sameValue({ rest: false }, { rest: true }, field), false)
  assert.equal(sameValue(null, undefined, field), true)
})

test('motion: the account page is one step in from the home screen', async () => {
  const { slideOf } = await import('../src/shared/motion.js')
  assert.equal(slideOf({ name: 'home', params: {} }, { name: 'account', params: {} }), 'forward')
  assert.equal(slideOf({ name: 'account', params: {} }, { name: 'home', params: {} }), 'back')
  assert.equal(slideOf({ name: 'account', params: {} }, { name: 'action', params: { action: '3' } }), 'same')
})

test('companies: ticking, working in one alone, and what the bar shows', async () => {
  const { alone, shownOf, ticked } = await import('../src/app/companies.js')
  assert.deepEqual(ticked([1], 3, true), [1, 3]) // the current one stays current
  assert.deepEqual(ticked([1, 3], 3, true), [1, 3])
  assert.deepEqual(ticked([1, 3], 1, false), [3]) // the next one becomes current
  assert.deepEqual(ticked([3], 3, false), [3]) // the last one stays: a person always works somewhere
  assert.deepEqual(ticked([1, 3], 7, false), [1, 3])
  assert.deepEqual(alone(3), [3])
  const companies = [{ id: 1, name: 'North' }, { id: 3, name: 'South' }]
  assert.deepEqual(shownOf(companies, [3, 1]), { name: 'South', more: 1 })
  assert.deepEqual(shownOf(companies, [1]), { name: 'North', more: 0 })
  assert.deepEqual(shownOf(companies, []), { name: '', more: 0 })
})

test('companies: branches stand under their parent and are ticked with it', async () => {
  const { alone, ticked, treeOf } = await import('../src/app/companies.js')
  const own = [
    { id: 5, name: 'Dock', parent_id: 3 },
    { id: 2, name: 'Beta', parent_id: null },
    { id: 3, name: 'North', parent_id: 2 },
    { id: 4, name: 'South', parent_id: 2 },
    { id: 1, name: 'Main', parent_id: null },
  ]
  assert.deepEqual(treeOf(own).map((row) => `${row.depth} ${row.name}`), ['0 Beta', '1 North', '2 Dock', '1 South', '0 Main'])
  // Only the branch is theirs: the companies above it are names, not theirs to tick.
  const rows = treeOf([own[0]], [own[2], own[1]])
  assert.deepEqual(rows.map((row) => [row.depth, row.name, row.mine]), [[0, 'Beta', false], [1, 'North', false], [2, 'Dock', true]])
  assert.deepEqual(ticked([1], 2, true, own), [1, 2, 3, 5, 4])
  assert.deepEqual(ticked([1, 3], 2, true, own), [1, 3, 2, 5, 4]) // what was ticked keeps its place
  assert.deepEqual(ticked([1, 2, 3, 5, 4], 3, false, own), [1, 2, 4])
  const all = [2, 3, 5, 4]
  assert.equal(ticked(all, 2, false, own), all) // it would leave nowhere to work
  assert.deepEqual(alone(3, own), [3, 5])
})

test('trail: the address holds the screens a person came through', async () => {
  const { cutTo, depthOfTrail, routeOf, shownOf, trailOf, withLink, withRecord } = await import('../src/shared/trail.js')
  const at = (...trail) => ({ name: 'action', params: { action: '6', trail } })
  assert.equal(trailOf({ name: 'home', params: {} }), null)
  assert.equal(trailOf(undefined), null)
  assert.deepEqual(trailOf(at()), { action: 6, record: '', links: [], from: null })
  assert.deepEqual(trailOf({ name: 'action', params: { action: '6' } }), { action: 6, record: '', links: [], from: null })
  assert.deepEqual(trailOf(at('new')), { action: 6, record: 'new', links: [], from: null })
  const deep = trailOf(at('12', 'm', 'res.partner', '7', 'm', 'res.company', '1'))
  assert.deepEqual(deep, { action: 6, record: 12, links: [{ model: 'res.partner', id: 7 }, { model: 'res.company', id: 1 }], from: null })
  // What does not read as a trail is left off where it stops reading as one.
  assert.deepEqual(trailOf(at('twelve')), { action: 6, record: '', links: [], from: null })
  assert.deepEqual(trailOf(at('12', 'm', 'res.partner')), { action: 6, record: 12, links: [], from: null })
  assert.deepEqual(trailOf(at('12', 'x', 'res.partner', '7')), { action: 6, record: 12, links: [], from: null })
  assert.deepEqual(trailOf(at('12', 'm', 'res.partner', '7', 'm', 'res.company', 'one')).links, [{ model: 'res.partner', id: 7 }])
  assert.deepEqual(trailOf(at('new', 'm', 'res.partner', '7')).links, []) // nothing is reached from a record not made yet

  assert.deepEqual([depthOfTrail(trailOf(at())), depthOfTrail(trailOf(at('new'))), depthOfTrail(deep)], [1, 2, 4])
  assert.deepEqual(shownOf(trailOf(at())), null)
  assert.deepEqual(shownOf(trailOf(at('new'))), { model: '', id: 0 })
  assert.deepEqual(shownOf(trailOf(at('12'))), { model: '', id: 12 })
  assert.deepEqual(shownOf(deep), { model: 'res.company', id: 1 })

  // An address made from a trail reads back as the same trail, and carries the query as it is.
  const made = routeOf(deep, { m: '9', q: 'ada' })
  assert.deepEqual(made, { name: 'action', params: { action: '6', trail: ['12', 'm', 'res.partner', '7', 'm', 'res.company', '1'] }, query: { m: '9', q: 'ada' } })
  assert.deepEqual(trailOf(made), deep)
  assert.deepEqual(routeOf(trailOf(at())).params.trail, [])

  // A breadcrumb leads to the first screens of the trail; a link adds one; another record starts over.
  assert.deepEqual(cutTo(deep, 1), { action: 6, record: '', links: [], from: null })
  assert.deepEqual(cutTo(deep, 2), { action: 6, record: 12, links: [], from: null })
  assert.deepEqual(cutTo(deep, 3), { action: 6, record: 12, links: [{ model: 'res.partner', id: 7 }], from: null })
  assert.deepEqual(cutTo(deep, 9), deep)
  assert.deepEqual(withLink(trailOf(at('12')), 'res.partner', 7), { action: 6, record: 12, links: [{ model: 'res.partner', id: 7 }], from: null })
  assert.deepEqual(withRecord(deep, 'new'), { action: 6, record: 'new', links: [], from: null })
  assert.equal(deep.links.length, 2) // none of them changed the trail it was given
})

test('trail: what a list shows is kept in the address beside the menu', async () => {
  const { listQuery, listState, sameAddress, sameQuery } = await import('../src/shared/trail.js')
  const nothing = { text: '', said: '', compare: '', filters: [], group: '', order: '', kind: '', chart: '', table: '', at: '', scale: '', tint: '', rows: '', within: '', withinName: '', custom: '', offset: 0, top: 0, range: '', end: false }
  assert.deepEqual(listState({}), nothing)
  assert.deepEqual(listState(undefined), nothing)
  const shown = { text: 'ada', said: '[{"f":"who","id":5,"l":"Ada"}]', compare: 'year', filters: ['people', 'mine'], group: 'kind', order: 'name desc', kind: 'kanban', chart: 'pie,amount,who,,,', table: 'amount,who,', at: '', scale: '', tint: '', rows: '', within: '[["who","=",5]]', withinName: 'Ada', custom: '[{"domain":[["who","!=",false]],"words":"Who is set"}]', offset: 160, top: 4012, range: '101-500', end: false }
  const query = listQuery({ m: '9', q: 'old', p: '80', a: '7' }, shown)
  assert.deepEqual(query, { m: '9', q: 'ada', s: '[{"f":"who","id":5,"l":"Ada"}]', j: 'year', f: 'people,mine', g: 'kind', o: 'name desc', v: 'kanban', p: '160', a: '4012', x: '101-500', c: 'pie,amount,who,,,', r: 'amount,who,', d: '[["who","=",5]]', dn: 'Ada', u: '[{"domain":[["who","!=",false]],"words":"Who is set"}]' })
  assert.deepEqual(listState(query), shown)
  assert.deepEqual(listQuery(query, nothing), { m: '9' }) // nothing empty is written
  // A page that is no page (typed by hand) is the first page; a part given twice is not read.
  assert.equal(listState({ p: '-80' }).offset, 0)
  assert.equal(listState({ p: 'x' }).offset, 0)
  assert.equal(listState({ p: '1.5' }).offset, 0)
  assert.equal(listState({ a: '-3' }).top, 0)
  assert.equal(listQuery({}, { ...nothing, top: 9 }).a, undefined) // a record on top only says something deep in the list
  assert.equal(listQuery({}, { ...nothing, offset: 160, end: true }).e, '1') // the end is kept for a page that has one
  assert.equal(listQuery({}, { ...nothing, offset: 0, end: true }).e, undefined) // the end of a short list is its start
  assert.equal(listState({ p: '160', e: '1' }).end, true)
  assert.equal(listState({ e: 'yes' }).end, false)
  assert.deepEqual(listState({ q: ['a', 'b'] }), nothing)

  assert.ok(sameQuery({ m: '9', q: 'ada' }, { q: 'ada', m: 9 }))
  assert.ok(sameQuery({}, undefined))
  assert.ok(!sameQuery({ m: '9' }, { m: '9', q: 'ada' }))
  assert.ok(sameAddress('/a/3?q=gr%C3%BCn', '/a/3?q=grün'))
  assert.ok(!sameAddress('/a/4', '/a/3'))
  assert.ok(sameAddress('/a/3?q=%', '/a/3?q=%') && !sameAddress('/a/3?q=%', '/a/4')) // typed wrong: compared, not stopped at
  assert.ok(!sameQuery({ m: '9', q: 'ada' }, { m: '9', q: 'bob' }))
})
