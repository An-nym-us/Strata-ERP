// Unit tests of what the debug view tree works out: the rows that are open, the text between
// elements, where search text is found, the paths above a find, and an element's XPath.
import assert from 'node:assert/strict'
import { test } from 'node:test'

import { allFoldPaths, findRows, initiallyOpen, pathsAbove, readViewTree, treeRows, xpathOf } from '../src/debug/view-tree.js'

// Reads XML that must be well-formed into its outermost element.
function rootOf(source) {
  const { root, problem } = readViewTree(source)
  assert.equal(problem, '')
  return root
}

// The paths of the rows in the order they are drawn.
function pathsOf(rows) {
  return rows.map((row) => row.path)
}

const formXml = `<form>
  <sheet>
    <group name="contact">
      <field name="name"/>
      <field name="email"/>
    </group>
    <group name="other">
      <field name="code"/>
    </group>
  </sheet>
</form>`

const searchXml = `<form>
  <group name="contact">
    <field name="partner_id" string="Partner"/>
    <field name="email"/>
  </group>
  <notebook>
    <page name="notes">
      <field name="note">Call Partner soon</field>
    </page>
  </notebook>
</form>`

test('rows are drawn only where their ancestors are open, at their depth', () => {
  const root = rootOf(formXml)
  assert.deepEqual(treeRows(root, new Set(), ''), [
    { path: '0', depth: 0, tag: 'form', attrs: [], text: '', folds: true, isOpen: false, found: false },
  ])
  assert.deepEqual(pathsOf(treeRows(root, undefined, '')), ['0'])

  let rows = treeRows(root, new Set(['0']), '')
  assert.deepEqual(pathsOf(rows), ['0', '0/0'])
  assert.equal(rows[0].isOpen, true)
  assert.deepEqual(rows[1], { path: '0/0', depth: 1, tag: 'sheet', attrs: [], text: '', folds: true, isOpen: false, found: false })

  rows = treeRows(root, new Set(['0', '0/0']), '')
  assert.deepEqual(pathsOf(rows), ['0', '0/0', '0/0/0', '0/0/1'])
  assert.deepEqual(rows.map((row) => row.depth), [0, 1, 2, 2])
  assert.deepEqual(rows[2], { path: '0/0/0', depth: 2, tag: 'group', attrs: [['name', 'contact']], text: '', folds: true, isOpen: false, found: false })

  rows = treeRows(root, new Set(['0', '0/0', '0/0/0']), '')
  assert.deepEqual(pathsOf(rows), ['0', '0/0', '0/0/0', '0/0/0/0', '0/0/0/1', '0/0/1'])
  assert.deepEqual(rows[3], { path: '0/0/0/0', depth: 3, tag: 'field', attrs: [['name', 'name']], text: '', folds: false, isOpen: false, found: false })
  assert.equal(rows[4].depth, 3)
  assert.equal(rows[5].isOpen, false)
})

test('the two outermost levels start unfolded, and unfolding all opens every element that folds', () => {
  const root = rootOf(formXml)
  assert.deepEqual([...initiallyOpen(root)], ['0', '0/0'])
  assert.deepEqual(pathsOf(treeRows(root, initiallyOpen(root), '')), ['0', '0/0', '0/0/0', '0/0/1'])
  assert.deepEqual(allFoldPaths(root), ['0', '0/0', '0/0/0', '0/0/1'])
  assert.deepEqual(allFoldPaths(null), [])
})

test('text between elements is a row of its own under its element', () => {
  const root = rootOf('<form><label for="x">Partner &amp; name</label><p>Hi <b>there</b>!</p></form>')
  const rows = treeRows(root, new Set(['0', '0/0', '0/1', '0/1/1']), '')
  assert.deepEqual(pathsOf(rows), ['0', '0/0', '0/0/0', '0/1', '0/1/0', '0/1/1', '0/1/1/0', '0/1/2'])
  assert.equal(rows[1].folds, true) // its text is a child row, so it can hide it
  assert.deepEqual(rows[2], { path: '0/0/0', depth: 2, tag: '', attrs: [], text: 'Partner & name', folds: false, isOpen: false, found: false })
  assert.deepEqual(rows[4], { path: '0/1/0', depth: 2, tag: '', attrs: [], text: 'Hi ', folds: false, isOpen: false, found: false })
  assert.equal(rows[5].tag, 'b')
  assert.equal(rows[5].folds, true)
  assert.equal(rows[6].text, 'there')
  assert.equal(rows[6].depth, 3)
  assert.equal(rows[7].text, '!')
  assert.equal(xpathOf(root, '0/0/0'), '') // text has no XPath of its own
  assert.deepEqual(allFoldPaths(root), ['0', '0/0', '0/1', '0/1/1'])

  // Whitespace-only CDATA is kept by the parser but is not a row; the later element keeps its place.
  const spaced = rootOf('<form><![CDATA[   ]]><label>x</label></form>')
  assert.deepEqual(pathsOf(treeRows(spaced, new Set(['0']), '')), ['0', '0/1'])
})

test('an element with no children does not fold, even when its path is in the open set', () => {
  const root = rootOf('<form><field name="a"/><group name="g"><!-- remark --></group><empty></empty></form>')
  const rows = treeRows(root, new Set(['0', '0/0', '0/1', '0/2']), '')
  assert.deepEqual(pathsOf(rows), ['0', '0/0', '0/1', '0/2'])
  for (const row of rows.slice(1)) {
    assert.equal(row.folds, false)
    assert.equal(row.isOpen, false)
  }
  assert.deepEqual(rows[1].attrs, [['name', 'a']])
  assert.deepEqual(allFoldPaths(root), ['0'])
  assert.deepEqual([...initiallyOpen(root)], ['0'])
})

test('search finds text in tags, attribute names and values and text, in either case', () => {
  const root = rootOf(searchXml)
  assert.deepEqual(findRows(root, ''), [])
  assert.deepEqual(findRows(root, '   '), [])
  assert.deepEqual(findRows(root, 'absent'), [])
  assert.deepEqual(findRows(root, 'notebook'), ['0/1'])
  assert.deepEqual(findRows(root, 'NOTEBOOK'), ['0/1'])
  assert.deepEqual(findRows(root, 'string'), ['0/0/0'])
  assert.deepEqual(findRows(root, 'STRING'), ['0/0/0'])
  assert.deepEqual(findRows(root, 'contact'), ['0/0'])
  assert.deepEqual(findRows(root, 'email'), ['0/0/1'])
  assert.deepEqual(findRows(root, 'field'), ['0/0/0', '0/0/1', '0/1/0/0'])
  assert.deepEqual(findRows(root, 'PARTNER'), ['0/0/0', '0/1/0/0/0'])
  assert.deepEqual(findRows(root, 'Soon'), ['0/1/0/0/0'])
  assert.deepEqual(findRows(root, 'form'), ['0'])

  const rows = treeRows(root, new Set(allFoldPaths(root)), 'PARTNER')
  assert.deepEqual(rows.filter((row) => row.found).map((row) => row.path), ['0/0/0', '0/1/0/0/0'])
  assert.equal(rows.find((row) => row.path === '0/0').found, false)
  assert.equal(rows.find((row) => row.path === '0/1/0/0/0').text, 'Call Partner soon')
})

test('pathsAbove gives the elements to unfold to show a row, and opening them draws it', () => {
  assert.deepEqual(pathsAbove('0'), [])
  assert.deepEqual(pathsAbove(''), [])
  assert.deepEqual(pathsAbove(null), [])
  assert.deepEqual(pathsAbove('0/2/1'), ['0', '0/2'])
  assert.deepEqual(pathsAbove('0/2/1/0'), ['0', '0/2', '0/2/1'])

  const root = rootOf(searchXml)
  assert.deepEqual(pathsOf(treeRows(root, new Set(), 'Soon')), ['0'])
  const found = findRows(root, 'Soon')
  assert.deepEqual(found, ['0/1/0/0/0'])
  const rows = treeRows(root, new Set(pathsAbove(found[0])), 'Soon')
  assert.deepEqual(pathsOf(rows), ['0', '0/0', '0/1', '0/1/0', '0/1/0/0', '0/1/0/0/0'])
  assert.equal(rows[5].depth, 4)
  assert.equal(rows[5].found, true)
  assert.deepEqual(rows.slice(0, 5).map((row) => row.found), [false, false, false, false, false])
})

test('xpathOf uses a name no other element of its tag has, else the nearest uniquely named element above', () => {
  const root = rootOf(`<form>
  <sheet>
    <group name="contact">
      <field name="partner_id"/>
      <field name="email"/>
    </group>
    <group name="other">
      <field name="email"/>
    </group>
  </sheet>
</form>`)
  assert.equal(xpathOf(root, '0/0/0/0'), "//field[@name='partner_id']")
  assert.equal(xpathOf(root, '0/0/0'), "//group[@name='contact']")
  assert.equal(xpathOf(root, '0/0/1'), "//group[@name='other']")
  assert.equal(xpathOf(root, '0/0/0/1'), "//group[@name='contact']/field[2]")
  assert.equal(xpathOf(root, '0/0/1/0'), "//group[@name='other']/field")
  assert.equal(xpathOf(rootOf('<form><group name="same"><field name="same"/></group></form>'), '0/0/0'), "//field[@name='same']")
})

test('a repeated name above is not used as an anchor, nor is a target name used twice', () => {
  const root = rootOf('<form><sheet><group name="contact"><field name="email"/></group><group name="contact"><field name="email"/></group></sheet></form>')
  assert.equal(xpathOf(root, '0/0/0/0'), '/form/sheet/group[1]/field')
  assert.equal(xpathOf(root, '0/0/1/0'), '/form/sheet/group[2]/field')
  assert.equal(xpathOf(root, '0/0/0'), '/form/sheet/group[1]')
})

test('xpathOf names nothing unnamed and walks from the top by place', () => {
  const root = rootOf('<form><sheet><group string="A"><field string="x"/><field/></group><group><field/></group></sheet></form>')
  assert.equal(xpathOf(root, '0'), '/form')
  assert.equal(xpathOf(root, '0/0'), '/form/sheet')
  assert.equal(xpathOf(root, '0/0/0'), '/form/sheet/group[1]')
  assert.equal(xpathOf(root, '0/0/0/1'), '/form/sheet/group[1]/field[2]')
  assert.equal(xpathOf(root, '0/0/1'), '/form/sheet/group[2]')
  assert.equal(xpathOf(root, '0/0/1/0'), '/form/sheet/group[2]/field')
  assert.equal(xpathOf(rootOf('<form><field name=""/></form>'), '0/0'), '/form/field')
})

test('a name with a quote uses the other quote, and with both quotes the place is used', () => {
  assert.equal(xpathOf(rootOf('<form><field name="it\'s"/></form>'), '0/0'), '//field[@name="it\'s"]')
  assert.equal(xpathOf(rootOf('<form><field name=\'say "hi"\'/></form>'), '0/0'), '//field[@name=\'say "hi"\']')
  assert.equal(xpathOf(rootOf('<form><field name="a\'b&quot;c"/><field name="plain"/></form>'), '0/0'), '/form/field[1]')
  assert.equal(xpathOf(rootOf('<form><field name="a\'b&quot;c"/><field name="plain"/></form>'), '0/1'), "//field[@name='plain']")
  assert.equal(xpathOf(rootOf('<form><group name="a\'b&quot;c"><field/></group></form>'), '0/0/0'), '/form/group/field')
  assert.equal(xpathOf(rootOf('<form><group name="it\'s"><field/></group></form>'), '0/0/0'), '//group[@name="it\'s"]/field')
})

test('xpathOf returns nothing for a path that is not an element', () => {
  const root = rootOf(formXml)
  assert.equal(xpathOf(root, '0/9'), '')
  assert.equal(xpathOf(root, '7/0'), '')
  assert.equal(xpathOf(root, '0/0/0/0/0'), '')
  assert.equal(xpathOf(root, '0/x'), '')
  assert.equal(xpathOf(root, ''), '')
  assert.equal(xpathOf(null, '0'), '')
})

test('empty text and broken XML give a message instead of a tree', () => {
  for (const empty of ['', '  \n\t ', null, undefined]) {
    const got = readViewTree(empty)
    assert.equal(got.root, null)
    assert.equal(got.problem, 'The view is empty.')
  }
  const mismatched = readViewTree('<form><field></form>')
  assert.equal(mismatched.root, null)
  assert.match(mismatched.problem, /not well-formed XML/u)
  assert.match(mismatched.problem, /<\/form> closes nothing/u)
  const unclosed = readViewTree('<form>')
  assert.equal(unclosed.root, null)
  assert.match(unclosed.problem, /<form> is never closed/u)
  assert.deepEqual(treeRows(null, new Set(), 'x'), [])
  assert.deepEqual(findRows(null, 'x'), [])
  assert.deepEqual(allFoldPaths(null), [])
  assert.deepEqual([...initiallyOpen(null)], [])
})

test('a view of 5,000 elements gives its rows, and only open ones are drawn', () => {
  const count = 5000
  let xml = '<form>'
  for (let at = 0; at < count - 1; at += 1) {
    xml += `<field name="f${at}"/>`
  }
  xml += '</form>'
  const root = rootOf(xml)
  assert.equal(treeRows(root, new Set(), '').length, 1)
  const rows = treeRows(root, new Set(['0']), '')
  assert.equal(rows.length, count)
  assert.deepEqual(rows[count - 1], { path: '0/4998', depth: 1, tag: 'field', attrs: [['name', 'f4998']], text: '', folds: false, isOpen: false, found: false })
  assert.deepEqual(findRows(root, 'f4998'), ['0/4998'])
  assert.equal(xpathOf(root, '0/4998'), "//field[@name='f4998']")
  assert.equal(treeRows(root, new Set(['0']), 'f4998').filter((row) => row.found).length, 1)
})
