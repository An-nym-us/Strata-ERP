// What the editor of a screen's XML offers while somebody types: what is being written at a place, whose fields count there, and
// that every element, attribute and value the apps' own views use is one it knows.
import assert from 'node:assert/strict'
import { readdirSync, readFileSync } from 'node:fs'
import { join } from 'node:path'
import { test } from 'node:test'
import { fileURLToPath } from 'node:url'

import { anchorsOf, readViewTree } from '../src/debug/view-tree.js'
import { ELEMENTS, modelAt, placeIn, WIDGETS, withWord, wordsAt } from '../src/debug/xml-words.js'
import { parseXml, walk } from '../src/views/xml.js'

const FIELDS = {
  'sale.order': [{ name: 'name', label: 'Number', type: 'char' }, { name: 'partner_id', label: 'Customer', type: 'many2one', model: 'res.partner' }, { name: 'line_ids', label: 'Lines', type: 'one2many', model: 'sale.line' }],
  'sale.line': [{ name: 'price', label: 'Price', type: 'float' }],
}
const known = (model) => FIELDS[model] || null
// Where "|" stands in a text: what is written there, and the words offered.
function at(text, extra = {}) {
  const caret = text.indexOf('|')
  const place = placeIn(text.replace('|', ''), caret)
  const offered = place ? wordsAt(place, { fields: known(modelAt(place, 'sale.order', known)) || [], ...extra }) : { from: 0, words: [] }
  return { place, from: offered.from, words: offered.words.map((one) => one.word) }
}

test('nothing is offered outside a tag, in a comment, or where a tag cannot begin', () => {
  for (const text of ['|', 'text |', '<!-- <field |', '<form>|', '<form/>|', '< |', '</form |', '<field name="a"|']) {
    assert.equal(at(text).place, null, text)
  }
})

test('a tag is offered by what may stand in the element it is in, those that begin with what is there first', () => {
  assert.equal(at('<|').words[0], 'xpath') // the changes themselves
  assert.deepEqual(at('<xp|').words, ['xpath'])
  assert.deepEqual(at('<xpath|').words, []) // nothing left to write
  assert.equal(at('<notebook position="inside"><|').words[0], 'page')
  assert.equal(at('<xpath expr="//notebook[1]" position="inside"><|').words[0], 'page')
  assert.equal(at('<xpath expr="//field[@name=\'line_ids\']/list" position="inside"><|').words[0], 'field')
  assert.equal(at('<field name="a" position="after"><|').words.includes('xpath'), false)
  assert.deepEqual(at('<field name="a" position="attributes"><|').words, ['attribute'])
  assert.deepEqual(at('<group><field name="a"/></|').words, ['group'])
  assert.deepEqual(at('</|').words, [])
})

test('an attribute is offered once, position only for a change, and a value by its attribute', () => {
  assert.equal(at('<field |').words.includes('position'), true)
  assert.equal(at('<field name="a" position="after"><field |').words.includes('position'), false)
  const second = at('<field name="a" na|').words
  assert.equal(second.includes('name'), false)
  assert.deepEqual(at('<xpath |').words, ['expr', 'position'])
  assert.deepEqual(at('<field position="|').words, ['after', 'before', 'inside', 'replace', 'attributes', 'move'])
  assert.deepEqual(at("<field position='b|").words, ['before', 'attributes'])
  assert.deepEqual(at('<graph type="|').words, ['bar', 'line', 'pie'])
  assert.deepEqual(at('<button type="|').words, ['object', 'action', 'linked', 'email', 'print'])
  assert.equal(at('<group position="attributes"><attribute name="|').words.includes('string'), true)
  assert.deepEqual(at('<list><field name="name" _width|').words, ['min_width', 'max_width'])
  assert.deepEqual(at('<field string="|').words, [])
  const anchors = [{ word: "//field[@name='name']", hint: 'Number' }, { word: '/form/sheet', hint: '' }]
  assert.deepEqual(at('<xpath expr="num|', { anchors }).words, ["//field[@name='name']"]) // found by its label
  assert.deepEqual(at('<xpath expr="//|', { anchors }).words, ["//field[@name='name']"])
})

test('a ribbon is offered with its words and its four colours, and a label on a card', () => {
  assert.deepEqual(at('<form><widget name="|').words, ['web_ribbon', 'user_access'])
  assert.deepEqual(at('<widget name="web_ribbon" t|').words.slice(0, 1), ['title'])
  assert.deepEqual(at('<widget name="web_ribbon" bg_color="|').words, ['text-bg-success', 'text-bg-info', 'text-bg-warning', 'text-bg-danger'])
  assert.ok(at('<kanban><card><l|').words.includes('label'))
  assert.ok(at('<kanban><card><div><l|').words.includes('label'))
})

// The looks the server holds to a type of field are known here by the same names, and what draws them holds them to the same types.
test('every look the server knows is offered', () => {
  const checks = readFileSync(new URL('../../src/views/ViewChecks.cpp', import.meta.url), 'utf8')
  const [, table] = /Draws = FixedMap<[^(]*\((.*)\);/u.exec(checks)
  const names = [...table.matchAll(/\{"(\w+)", /gu)].map(([, name]) => name)
  assert.ok(names.length > 20, `${names.length} looks were read`)
  assert.deepEqual(names.filter((name) => !WIDGETS.includes(name)), [])
})

test('fields are those of the model the place belongs to', () => {
  assert.deepEqual(at('<field name="|').words, ['name', 'partner_id', 'line_ids'])
  assert.deepEqual(at('<field name="cust|').words, ['partner_id'])
  assert.deepEqual(at('<field name="line_ids" position="after"><field name="|').words, ['name', 'partner_id', 'line_ids'])
  assert.deepEqual(at('<field name="line_ids" position="inside"><field name="|').words, ['price'])
  assert.deepEqual(at('<field name="name" position="after"><field name="line_ids"><list><field name="|').words, ['price'])
  assert.deepEqual(at('<xpath expr="//field[@name=\'line_ids\']/list" position="inside"><field name="|').words, ['price'])
  assert.deepEqual(at('<xpath expr="//field[@name=\'line_ids\']" position="after"><field name="|').words, ['name', 'partner_id', 'line_ids'])
  assert.deepEqual(at('<xpath expr="//field[@name=\'line_ids\']/list/field[@name=\'price\']" position="after"><field name="|').words, ['price'])
  assert.deepEqual(at('<field name="unknown"><list><field name="|').words, ['name', 'partner_id', 'line_ids'])
  assert.equal(modelAt(placeIn('<field name="line_ids"><list><field name="', 42), 'sale.order', () => null), 'sale.order') // not known yet
})

test('in an expression the word being written is completed, not the whole of it', () => {
  const got = at('<field name="name" invisible="not par|')
  assert.deepEqual(got.words, ['partner_id'])
  assert.equal(got.from, '<field name="name" invisible="not '.length)
  assert.deepEqual(at('<list default_order="name, pri|').words, []) // of the lines, not of the order
})

test('a word put in brings what belongs to it, and never what is there already', () => {
  const put = (text, word) => {
    const caret = text.indexOf('|')
    const plain = text.replace('|', '')
    const place = placeIn(plain, caret)
    const got = withWord(plain, caret, place, wordsAt(place).from, word)
    const after = plain.slice(0, got.from) + got.put + plain.slice(caret)
    return [`${after.slice(0, got.caret)}|${after.slice(got.caret)}`, got.more]
  }
  assert.deepEqual(put('<field na|/>', 'name'), ['<field name="|"/>', true])
  assert.deepEqual(put('<field na|="a"/>', 'name'), ['<field name|="a"/>', false])
  assert.deepEqual(put('<fi|', 'field'), ['<field|', false])
  assert.deepEqual(put('<group></gr|', 'group'), ['<group></group>|', false])
  assert.deepEqual(put('<group></|>', 'group'), ['<group></group|>', false])
  assert.deepEqual(put('<field position="af|"/>', 'after'), ['<field position="after|"/>', false])
})

test('the elements to change are named as an XPath finds them', () => {
  const { root } = readViewTree('<form><sheet><group name="main" string="Main"><field name="a"/><group/></group><separator/></sheet></form>')
  assert.deepEqual(anchorsOf(root), [
    { word: '/form/sheet', hint: '' },
    { word: "//group[@name='main']", hint: 'Main' },
    { word: "//field[@name='a']", hint: '' },
  ])
})

// Every view the apps ship: a tag or attribute added to one is to be offered as well.
const appsFolder = fileURLToPath(new URL('../../apps', import.meta.url))
function shippedViews() {
  const files = readdirSync(appsFolder, { recursive: true }).map(String).filter((name) => name.endsWith('.xml') && !name.includes('node_modules'))
  return files.flatMap((name) => {
    const text = readFileSync(join(appsFolder, name), 'utf8').replace(/<\?xml[^>]*\?>/u, '')
    return walk(parseXml(text)).filter((node) => node.tag === 'field' && node.attrs.name === 'arch').flatMap((arch) => arch.children.filter((child) => child.tag).map((child) => ({ name, root: child })))
  })
}

test('every element, attribute, widget and position the apps write is known to the editor', () => {
  const views = shippedViews()
  assert.ok(views.length > 50, `${views.length} views were read`)
  const strange = new Set()
  const anywhere = new Set(['string', 'class', 'groups', 'and_groups', 'invisible', 'position'])
  for (const { name, root } of views) {
    for (const node of [root, ...walk(root)]) {
      const element = ELEMENTS[node.tag]
      if (!element) {
        strange.add(`<${node.tag}> in ${name}`)
        continue
      }
      Object.keys(node.attrs).filter((one) => !anywhere.has(one) && !element.attrs.includes(one)).forEach((one) => strange.add(`<${node.tag} ${one}> in ${name}`))
      if (node.attrs.widget && !WIDGETS.includes(node.attrs.widget)) {
        strange.add(`widget ${node.attrs.widget} in ${name}`)
      }
    }
  }
  assert.deepEqual([...strange], [])
})
