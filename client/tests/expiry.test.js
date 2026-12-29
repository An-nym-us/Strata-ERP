// Unit tests of the day an API key or AI agent works until: the last second of the chosen day
// where the person is, sent as UTC, and the day it reads back as on their clock.
import assert from 'node:assert/strict'
import { test } from 'node:test'

import { endOfDay, formatMoment, setFormats, wallOf } from '../src/server/moments.js'
import { formatValue } from '../src/shared/format.js'
import { sourceOf } from './component.js'

const inZone = (zone, dateFormat = 'iso') => setFormats({ tz: zone, date_format: dateFormat, time_format: '24', number_format: 'comma_dot' })
const sourceIn = (file) => sourceOf(new URL(file, import.meta.url))

test('an expiry day ends at the last second of that day where the person is, written as UTC', () => {
  inZone('America/Chicago') // six hours behind UTC in December
  assert.equal(endOfDay('2026-12-31'), '2027-01-01 05:59:59')
  inZone('UTC')
  assert.equal(endOfDay('2026-12-31'), '2026-12-31 23:59:59')
  inZone('Australia/Brisbane') // ten hours ahead of UTC, with no summer time
  assert.equal(endOfDay('2026-12-31'), '2026-12-31 13:59:59')
})

test("an expiry day follows the person's clock on the days it changes", () => {
  inZone('America/Chicago')
  assert.equal(endOfDay('2026-03-08'), '2026-03-09 04:59:59') // the day the clock goes forward
  assert.equal(endOfDay('2026-11-01'), '2026-11-02 05:59:59') // the day it goes back
})

test('a day chosen as today ends in the future', () => {
  for (const zone of ['America/Chicago', 'UTC', 'Australia/Brisbane']) {
    inZone(zone)
    const now = Date.now()
    const wall = wallOf(now, zone)
    const today = `${String(wall.year).padStart(4, '0')}-${String(wall.month).padStart(2, '0')}-${String(wall.day).padStart(2, '0')}`
    assert.ok(Date.parse(`${endOfDay(today).replace(' ', 'T')}Z`) > now, `${zone}: ${today} has not ended yet`)
  }
})

test('the day an expiry was chosen for reads back as that same day where the person is', () => {
  for (const zone of ['America/Chicago', 'UTC', 'Australia/Brisbane']) {
    inZone(zone)
    const stored = endOfDay('2026-12-31')
    assert.equal(formatMoment(stored, 'day'), '2026-12-31', zone)
    assert.equal(formatValue(stored, { type: 'datetime' }, 'day'), '2026-12-31', zone)
  }
  inZone('America/Chicago', 'mdy')
  assert.equal(formatMoment(endOfDay('2026-12-31'), 'day'), '12/31/2026') // in the date format the person chose
})

test('an empty or unreadable day names no expiry moment', () => {
  inZone('America/Chicago')
  for (const day of ['', null, undefined, 'soon', '2026-12-31 00:00:00', '2026-12-31T00:00:00']) {
    assert.equal(endOfDay(day), '', String(day))
  }
})

test('both screens send the chosen expiry day through the one shared helper', () => {
  const account = sourceIn('../src/people/AccountScreen.vue')
  const agents = sourceIn('../src/agents/AgentList.vue')
  for (const [name, source] of [['AccountScreen.vue', account], ['AgentList.vue', agents]]) {
    assert.match(source, /import \{ endOfDay \} from '\.\.\/server\/moments\.js'/u, `${name} imports the shared helper`)
    assert.match(source, /endOfDay\(data\.until\)/u, `${name} sends the chosen day through it`)
    assert.doesNotMatch(source, /00:00:00/u, `${name} no longer sends midnight UTC`)
  }
})

test('both expiry lists show the day the expiry falls on where the person is, not the UTC day', () => {
  const keys = sourceIn('../src/people/KeyList.vue')
  const agents = sourceIn('../src/agents/AgentList.vue')
  assert.match(keys, /import \{ formatValue \} from '\.\.\/shared\/format\.js'/u)
  assert.ok(keys.includes("const day = (text) => formatValue(text, { type: 'datetime' }, 'day')"))
  assert.doesNotMatch(keys, /\.slice\(0, 10\)/u, 'KeyList no longer cuts the UTC text')
  assert.ok(keys.includes("t('works until {0}', day(key.expiration_date))"))
  assert.ok(agents.includes("const day = (text) => formatValue(text, { type: 'datetime' }, 'day')"))
  assert.ok(agents.includes("t('works until {0}', day(agent.expiration_date))"))
})
