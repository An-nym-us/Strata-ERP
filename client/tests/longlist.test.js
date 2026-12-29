// Unit tests of lists of any length: what is read when, what is drawn, and how the list is kept in step.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { doTimes, rememberValues } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { api } = await import('../src/server/api.js')
const { CHUNK, MOST, lengthOf, lineCount, linesBetween, missingAmong, newStretch, recordsHeld, stretchReader } = await import('../src/lists/longlist.js')
const { drawnLines } = await import('../src/lists/scrolling.js')

// A server with the records 1 to `count`; gives what it was asked.
function serve(count) {
  const asked = []
  let ids = Array.from({ length: count }, (_, at) => at + 1)
  api.model = async (model, action, body) => {
    asked.push(body)
    const [[name, , wanted] = []] = body.domain
    if (name === 'id') {
      return { records: wanted.filter((id) => ids.includes(id)).reverse().map((id) => ({ id, name: `n${id}` })) } // in any order
    }
    const found = ids.slice(body.offset || 0, (body.offset || 0) + body.limit)
    return { ids: found, more: ids.length > (body.offset || 0) + body.limit }
  }
  return { asked, drop: (id) => (ids = ids.filter((one) => one !== id)) }
}
const record = (id) => ({ id, name: `n${id}` })
const clone = (value) => JSON.parse(JSON.stringify(value))

test('a long list asks once for its ids, and then for the chunks looked at and no others', async () => {
  const { asked } = serve(1000)
  const { need } = stretchReader((...given) => api.model(...given), 'm', ['name'])
  const stretch = newStretch({ domain: [], total: 1000, records: Array.from({ length: CHUNK }, (_, at) => record(at + 1)) })
  await Promise.all([need(stretch, 500, 520), need(stretch, 505, 525)])
  assert.equal(asked.length, 2) // the ids, and one chunk for both
  assert.deepEqual([stretch.loaded.get(500).id, stretch.loaded.get(520).id, stretch.loaded.has(560)], [501, 521, false])
  await need(stretch, 470, 485) // over the end of a chunk: the one before it as well
  assert.equal(asked.length, 3)
  await need(stretch, 0, CHUNK)
  await need(stretch, 990, 1000)
  assert.equal(asked.length, 4) // the first chunk was here from the start
  assert.equal(asked[3].domain[0][2].length, 1000 % CHUNK)
  assert.equal(stretch.total, 1000)
})

test('what came or went since the list was opened is put right by its ids; a record gone later says so', async () => {
  const server = serve(300)
  server.drop(2)
  const { need, readIds } = stretchReader((...asked) => api.model(...asked), 'm', ['name'])
  const stretch = newStretch({ domain: [], total: 300, records: [record(1), record(2), record(3)] })
  await readIds(stretch)
  assert.equal(stretch.total, 299)
  assert.deepEqual([...stretch.loaded.keys()], [0])
  server.drop(200)
  await need(stretch, 160, 220)
  assert.deepEqual([stretch.loaded.get(198).gone, stretch.loaded.get(199).id], [true, 201])
})

test('a list goes on after a failure: the next look asks again', async () => {
  serve(300)
  const putBack = rememberValues(api, 'model')
  api.model = async () => {
    throw new Error('not now')
  }
  const { need } = stretchReader((...asked) => api.model(...asked), 'm', ['name'])
  const stretch = newStretch({ domain: [], total: 300 })
  await assert.rejects(need(stretch, 0, 10), /not now/u)
  putBack()
  await need(stretch, 0, 10)
  assert.equal(stretch.loaded.get(9).id, 10)
})

test('ids are found from the record a stretch starts at, never by an offset above what one can scroll', async () => {
  let asked = []
  const putBack = rememberValues(api, 'model')
  api.model = async (model, action, body) => {
    asked.push(clone(body))
    return { ids: [7, 8], more: true }
  }
  const { readIds } = stretchReader((...one) => api.model(...one), 'm', ['name'])
  const found = newStretch({ domain: [], base: MOST + 10, total: MOST + 20, first: 7 })
  await readIds(found)
  assert.equal(asked.length, 1)
  assert.equal(asked[0].from, 7)
  assert.equal(asked[0].offset, undefined)
  assert.deepEqual(found.ids, [7, 8])
  assert.equal(found.more, true)
  assert.equal(found.ends, false)
  asked = []
  api.model = async (model, action, body) => {
    asked.push(clone(body))
    return { ids: [], more: false }
  }
  const lost = newStretch({ domain: [], base: MOST + 10, total: MOST + 20, first: 7 })
  await readIds(lost)
  assert.equal(asked.length, 1) // only the look from the record: no offset would have found it
  assert.equal(asked[0].offset, undefined)
  assert.deepEqual(lost.ids, [])
  assert.equal(lost.ends, true)
  const tail = newStretch({ domain: [], base: 0, total: CHUNK, first: 7, positioned: false })
  await readIds(tail)
  assert.equal(asked.at(-1).offset, undefined) // a place not counted has no offset to fall back on either
  putBack()
})

test('only so many lines can be scrolled through, and only so many records are held', async () => {
  serve(MOST + 5)
  const { need } = stretchReader((...asked) => api.model(...asked), 'm', ['name'])
  const stretch = newStretch({ domain: [], total: 10000 })
  await need(stretch, 0, 10)
  assert.deepEqual([lengthOf(stretch), stretch.more], [MOST, true])
  await doTimes(100, (chunk) => need(stretch, chunk * CHUNK, (chunk + 1) * CHUNK))
  assert.ok(stretch.loaded.size <= 4000 + CHUNK && !stretch.loaded.has(0) && stretch.loaded.has((100 * CHUNK) - 1))
})

test('the lines of groups: a head each, their records when open, an empty one for what is not read yet', () => {
  const stretch = newStretch({ domain: [], total: 3, records: [record(1)] })
  const parts = [{ group: { label: 'a' }, stretch }, { group: { label: 'b' }, stretch: null }, { group: { label: 'c' }, stretch: newStretch({ domain: [], total: MOST + 1 }) }]
  assert.equal(lineCount(parts), 4 + 1 + MOST + 2)
  const lines = linesBetween(parts, 0, 6)
  assert.deepEqual(lines.map((one) => one.kind), ['group', 'record', 'record', 'record', 'group', 'group'])
  assert.deepEqual(missingAmong(lines).map(({ from, to }) => [from, to]), [[1, 3]])
  assert.deepEqual(linesBetween(parts, 2, 5).map((one) => one.at), [1, 2, undefined])
  assert.equal(linesBetween(parts, lineCount(parts) - 1, lineCount(parts))[0].kind, 'more')
  assert.deepEqual(recordsHeld(newStretch({ domain: [], total: 9, at: 3, records: [record(4)] })).map((one) => one.id), [4])
})

test('between two records that are held and not neighbours there is a gap', () => {
  const stretch = newStretch({ domain: [], total: 9, records: [record(1)] })
  stretch.loaded.set(5, record(6))
  assert.deepEqual(recordsHeld(stretch), [record(1), undefined, record(6)])
})

test('what is drawn holds all that is in sight, at the ends as well', () => {
  for (const [first, seen, all] of [[0, 20, 1000], [500, 20, 1000], [980, 20, 1000], [990, 20, 1000], [0, 200, 120]]) {
    const { from, to } = drawnLines(first, seen, all)
    assert.ok(from >= 0 && to <= all && from <= first && to >= Math.min(first + seen, all), `${first} ${seen} ${all}: ${from} ${to}`)
    assert.ok(to - from <= seen + 32)
  }
})
