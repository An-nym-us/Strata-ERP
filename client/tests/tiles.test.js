// The strip of numbers above a view: what its XML says, what is asked of the server, and how a number reads.
import assert from 'node:assert/strict'
import { test } from 'node:test'

globalThis.localStorage = { getItem: () => null, setItem: () => {} }
const { readTile, tilesOf, tileText } = await import('../src/boards/tiles.js')
const { parseXml } = await import('../src/views/xml.js')
const { setFormats } = await import('../src/server/moments.js')
setFormats({ tz: 'America/Chicago' })

const arch = parseXml(`<kanban>
  <tiles>
    <tile string="Mine" action="7" domain="[('user_id', '=', uid)]" tone="info"/>
    <tile string="Hours" action="7" domain="[('done', '&gt;=', 'today -30d')]" measure="hours:avg" widget="float_time"/>
    <tile string="Happy" action="7" domain="[('rating', '=', 'good')]" of="[('rating', '!=', False)]" tone="success"/>
    <tile string="Leads nowhere"/>
  </tiles>
  <card><field name="name"/></card>
</kanban>`)
const fields = { done: { name: 'done', type: 'datetime' } }
const noon = Date.UTC(2026, 11, 14, 18)
const [mine, hours, happy] = tilesOf(arch, { uid: 5 })

test('a view says which numbers stand above it, and one that opens nothing is none', () => {
  assert.deepEqual(tilesOf(arch, { uid: 5 }).map((tile) => [tile.label, tile.tone]), [['Mine', 'info'], ['Hours', 'plain'], ['Happy', 'success']])
  assert.deepEqual(mine.domain, [['user_id', '=', 5]])
  assert.deepEqual(tilesOf(parseXml('<kanban/>')), [])
  assert.deepEqual(tilesOf(undefined), [])
})

test('a number is asked for under the action\'s own conditions, with the days it names worked out', async () => {
  const asked = []
  const ask = async (body) => {
    asked.push(body)
    return { groups: [[4]] }
  }
  assert.equal(await readTile(ask, mine, { domain: [['team', '=', 1]] }, fields, noon), 4)
  assert.deepEqual(asked[0], { domain: [['team', '=', 1], ['user_id', '=', 5]], groupby: [], aggregates: ['__count'] })
  await readTile(ask, hours, { domain: [] }, fields, noon)
  assert.deepEqual(asked[1], { domain: [['done', '>=', '2026-11-14 06:00:00']], groupby: [], aggregates: ['hours:avg'] })
  assert.equal(await readTile(async () => ({ groups: [] }), mine, {}, fields, noon), null)
})

test('a share is of those it names, and nothing is said of none', async () => {
  const of = (part, whole) => async ({ domain }) => ({ groups: [[domain.length > 1 ? part : whole]] })
  assert.equal(await readTile(of(3, 4), happy, {}, fields, noon), 0.75)
  assert.equal(await readTile(of(null, 4), happy, {}, fields, noon), 0)
  assert.equal(await readTile(of(0, 0), happy, {}, fields, noon), null)
})

test('numbers read as what they are', () => {
  assert.equal(tileText(mine, 3.4), '3') // on its way up
  assert.equal(tileText(hours, 7.5), '7:30')
  assert.equal(tileText(happy, 0.756), '76 %')
  assert.equal(tileText(happy, null), '–')
  assert.equal(tileText({ ...hours, widget: '' }, 7.26), tileText({ ...hours, widget: '' }, 7.3))
})

test('a measured number keeps its decimal, as a count stays whole', () => {
  const average = { ...mine, measure: 'hours:avg' }
  assert.equal(tileText(average, 7.5), '7.5')
  assert.equal(tileText(average, 8), '8.0')
  assert.equal(tileText(average, 7.26), '7.3')
  assert.equal(tileText(average, 1234.56), '1,234.6')
  assert.equal(tileText(mine, 3.4), '3')
  assert.equal(tileText({ ...average, widget: 'float_time' }, 7.5), '7:30')
})
