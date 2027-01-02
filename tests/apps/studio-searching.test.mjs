// Tests of what Studio's editor does with the filters of a search (searching.js): which line parts nothing, what a filter by a date
// offers, the days that are kept with the first one, and the rules an app gave a filter.
import { beforeEach, test } from 'node:test'
import assert from 'node:assert/strict'

import { beginPanel, contentOf, editorPart, openPanel } from './studio-panel.mjs'

const { addDay, filtersOn, isIdle, offeredByItself, reachWords, rulesAt } = await editorPart('screens/searching.js')
beforeEach(beginPanel)

const openSearch = (inside) => openPanel(`<search><field name="name"/>${inside}</search>`, { kind: 'search' })
const LATE = '<filter name="late" string="Late" domain="[(\'state\', \'=\', \'sale\')]"/>'
const PAID = '<filter name="paid" string="Paid" domain="[(\'paid\', \'=\', True)]"/>'

test('a line parts nothing at an end or beside another one', async () => {
  const screen = await openSearch(`${LATE}<separator/>${PAID}<separator/><separator/>`)
  const lines = filtersOn(screen.arch).filter((node) => node.tag === 'separator')
  assert.deepEqual(lines.map((line) => isIdle(screen.arch, line)), [false, true, true])
})

test('what a filter by a date offers is said in a few words', () => {
  assert.equal(reachWords({ start_month: '-1', end_month: '0', start_year: '-2', end_year: '0' }), 'this month, last month, quarters, years')
})

test('the first filter by a date keeps those that were offered by themselves, and a second by the same day is not made', async () => {
  const screen = await openSearch(LATE)
  const offered = offeredByItself(screen, screen.arch).map((one) => one.field)
  assert.ok(offered.includes('due'), offered.join(' '))
  addDay(screen, 'due', true)
  await screen.settled()
  const dates = contentOf(screen).filter((one) => one.do === 'add').map((one) => one.new.date)
  assert.deepEqual(dates, offered)
  addDay(screen, 'due', true)
  await screen.settled()
  assert.equal(contentOf(screen).filter((one) => one.do === 'add').length, offered.length)
})

test('the rules of a filter are read where they are rules, and not where they ask for today', async () => {
  const screen = await openSearch(`${LATE}<filter name="old" string="Old" domain="[('due', '&lt;', today)]"/><filter name="by" string="By" context="{'group_by': 'state'}"/>`)
  const at = (name) => ({ tag: 'filter', name, nth: 1 })
  assert.deepEqual(rulesAt(screen, at('late')), { conditions: [['state', '=', 'sale']], isChanged: false })
  assert.deepEqual(rulesAt(screen, at('old')), { conditions: null, isChanged: false })
  assert.equal(rulesAt(screen, at('by')), null)
})
