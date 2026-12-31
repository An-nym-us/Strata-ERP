// Unit tests of what a view's options say of a day or a moment: how it reads, what its box holds and gives, and what is wrong with it.
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'

globalThis.localStorage = { getItem: () => null, setItem: () => {}, removeItem: () => {} }
const { boxKind, boxLimits, boxText, dateOptions, dateTrouble, dayText, isLater, otherDateOf, valueOfBox } = await import('../src/fields/date-options.js')
const { setFormats } = await import('../src/server/moments.js')

const day = { name: 'start', type: 'date' }
const moment = { name: 'start', type: 'datetime' }
const withOptions = (options, more = {}) => ({ name: 'start', options, ...more })
// Half past eight in the evening of December 31 in Chicago, where it is the next year already in UTC.
const NOW = Date.UTC(2027, 0, 1, 2, 30)

beforeEach(() => setFormats({ tz: 'America/Chicago', date_format: 'mdy', time_format: '12' }))

test('an option that is wrongly written counts as not said', () => {
  const nothing = { min: '', max: '', warnsFuture: false, pickedBy: 'date', rounding: 0, showsTime: true, showsDate: true, showsSeconds: true, alwaysRange: false }
  assert.deepEqual(dateOptions({}), nothing)
  assert.deepEqual(dateOptions(withOptions('{never closed')), nothing)
  assert.deepEqual(dateOptions(withOptions("{'min_date': '2026-02-30', 'max_date': 'tomorrow', 'warn_future': 'no', 'min_precision': 'constructor', 'rounding': 7, 'show_time': None, 'max_precision': 'years', 'numeric': True}")), nothing)
  for (const rounding of ["'5'", '0', '-5', '0.5', '2880']) {
    assert.equal(dateOptions(withOptions(`{'rounding': ${rounding}}`)).rounding, 0, rounding)
  }
  assert.deepEqual(
    dateOptions(withOptions("{'min_date': '2026-02-28', 'max_date': 'today', 'warn_future': 1, 'min_precision': 'months', 'rounding': 15, 'show_date': False, 'show_seconds': 0, 'always_range': True}")),
    { min: '2026-02-28', max: 'today', warnsFuture: true, pickedBy: 'month', rounding: 15, showsTime: true, showsDate: false, showsSeconds: false, alwaysRange: true },
  )
  assert.equal(dateOptions(withOptions("{'show_time': False, 'show_date': False}")).showsDate, true, 'something is always shown')
})

test('a month and a year read in the manner the person writes dates, and nothing else reads otherwise than before', () => {
  const months = withOptions("{'min_precision': 'months'}")
  for (const [format, text] of [['mdy', '12/2026'], ['dmy', '12/2026'], ['dmy_dot', '12.2026'], ['iso', '2026-12']]) {
    setFormats({ tz: 'America/Chicago', date_format: format })
    assert.equal(dayText('2026-12-01', day, months), text)
    assert.equal(dayText('2002-01-02', day, months), format === 'iso' ? '2002-01' : text.replace('12', '01').replace('2026', '2002'))
  }
  assert.equal(dayText('2026-12-01', day, withOptions("{'min_precision': 'years'}")), '2026')
  setFormats({ tz: 'America/Chicago' })
  assert.equal(dayText('2027-01-01 02:30:05', moment, months), '12/2026', 'the month there is on the clock of the person')
  assert.equal(dayText('2027-01-01 02:30:05', moment, {}), '12/31/2026 08:30:05 PM')
  assert.equal(dayText('2027-01-01 02:30:05', moment, withOptions("{'show_time': False}")), '12/31/2026')
  assert.equal(dayText('2027-01-01 02:30:05', moment, withOptions("{'show_date': False}")), '08:30:05 PM')
  assert.equal(dayText('2027-01-01 02:30:05', moment, withOptions("{'show_date': False, 'show_seconds': False}")), '08:30 PM')
  assert.equal(dayText('2026-12-31', day, withOptions("{'show_date': False}")), '12/31/2026', 'a day has no time to show')
  assert.equal(dayText('2026-12-31', day, {}), '12/31/2026')
})

test('no value, or one that is no day, reads as it always did', () => {
  for (const options of ["{'min_precision': 'months'}", "{'min_precision': 'years'}", "{'show_date': False}"]) {
    for (const field of [day, moment]) {
      assert.deepEqual([null, undefined, false, 'two words'].map((value) => dayText(value, field, withOptions(options))), ['', '', '', 'two words'])
    }
  }
  assert.equal(dayText(5, { type: 'integer' }, withOptions("{'min_precision': 'years'}")), '5')
})

test('a day or a moment is typed in as much of it as the view shows', () => {
  const kindOf = (options, field) => boxKind(dateOptions(withOptions(options)), field)
  assert.deepEqual(['', "{'show_time': False}", "{'show_date': False}", "{'min_precision': 'months'}", "{'min_precision': 'years'}"].map((options) => [kindOf(options, day), kindOf(options, moment)]), [
    ['date', 'datetime-local'], ['date', 'date'], ['date', 'time'], ['month', 'month'], ['year', 'year'],
  ])
  const textOf = (options, field, value) => boxText(value, field, dateOptions(withOptions(options)))
  const evening = '2027-01-01 02:30:05'
  assert.equal(textOf('', moment, evening), '2026-12-31T20:30:05')
  assert.equal(textOf("{'show_seconds': False}", moment, evening), '2026-12-31T20:30')
  assert.equal(textOf("{'show_date': False}", moment, evening), '20:30:05')
  assert.equal(textOf("{'show_date': False, 'show_seconds': False}", moment, evening), '20:30')
  assert.equal(textOf("{'show_time': False}", moment, evening), '2026-12-31')
  assert.equal(textOf('', day, '12026-12-31'), '12026-12-31', 'what was typed is not taken away')
  assert.equal(textOf("{'min_precision': 'months'}", day, '2026-12-05'), '2026-12')
  assert.equal(textOf("{'min_precision': 'years'}", day, '2026-12-05'), '2026')
  assert.deepEqual([textOf('', day, null), textOf('', moment, null), textOf("{'min_precision': 'years'}", day, undefined)], ['', '', ''])
})

test('what a box holds is given as the server takes it, and what the box does not show is kept', () => {
  const given = (text, options, field, before) => valueOfBox(text, { field, said: dateOptions(withOptions(options)), before }, NOW)
  const evening = '2027-01-01 02:30:05'
  assert.equal(given('', '', day, '2026-12-31'), null)
  assert.equal(given('2026-12-31', '', day), '2026-12-31')
  assert.equal(given('2026-12', "{'min_precision': 'months'}", day, '2026-05-17'), '2026-12-01')
  assert.equal(given('2026', "{'min_precision': 'years'}", day), '2026-01-01')
  assert.equal(given('2026-12-31T20:30:05', '', moment), evening)
  assert.equal(given('2026-12-05', "{'show_time': False}", moment, evening), '2026-12-06 02:30:05', 'the time it had')
  assert.equal(given('2026-12-05', "{'show_time': False}", moment, null), '2026-12-05 06:00:00', 'the start of the day in Chicago')
  assert.equal(given('2026-12', "{'min_precision': 'months'}", moment, null), '2026-12-01 06:00:00')
  assert.equal(given('09:15', "{'show_date': False}", moment, evening), '2026-12-31 15:15:00', 'the day it had')
  assert.equal(given('09:15', "{'show_date': False}", moment, null), '2026-12-31 15:15:00', 'today')
})

test('a moment is taken to the nearest step, and never into the next day', () => {
  const minutes = (text, rounding) => boxText(valueOfBox(text, { field: moment, said: dateOptions(withOptions(`{'rounding': ${rounding}}`)) }), moment, dateOptions({})).slice(0, 16)
  assert.equal(minutes('2026-12-31T14:07', 5), '2026-12-31T14:05')
  assert.equal(minutes('2026-12-31T14:08:40', 5), '2026-12-31T14:10')
  assert.equal(minutes('2026-12-31T14:07', 30), '2026-12-31T14:00')
  assert.equal(minutes('2026-12-31T23:59', 5), '2026-12-31T23:55')
  assert.equal(minutes('2026-12-31T14:07', 0), '2026-12-31T14:07')
  assert.equal(minutes('12026-12-31T14:07', 5), '', 'a year of five figures is no moment')
})

test('a box offers the days between the limits, and steps by what is rounded to', () => {
  const limitsOf = (options, field) => boxLimits(dateOptions(withOptions(options)), field, NOW)
  const both = "{'min_date': '2026-01-05', 'max_date': 'today'}"
  assert.deepEqual(limitsOf('', day), { min: null, max: null, step: null })
  assert.deepEqual(limitsOf(both, day), { min: '2026-01-05', max: '2026-12-31', step: null })
  assert.deepEqual(limitsOf('', moment), { min: null, max: null, step: 1 })
  assert.deepEqual(limitsOf(both, moment), { min: '2026-01-05T00:00', max: '2026-12-31T23:59:59', step: 1 })
  assert.deepEqual(limitsOf("{'min_date': '2026-01-05', 'show_date': False, 'show_seconds': False}", moment), { min: null, max: null, step: 60 })
  assert.equal(limitsOf("{'rounding': 15}", moment).step, 900)
})

test('a day outside its limits is told, by the day it is where the person is', () => {
  const troubleOf = (options, value, field = day) => dateTrouble(withOptions(options), field, { start: value }, NOW)
  const between = "{'min_date': '2026-12-05', 'max_date': 'today'}"
  assert.equal(troubleOf(between, '2026-12-04'), 'This may not be before 12/05/2026.')
  assert.deepEqual(['2026-12-05', '2026-12-31', null, undefined, false, 'two words'].map((value) => troubleOf(between, value)), ['', '', '', '', '', ''])
  assert.equal(troubleOf(between, '2027-01-01'), 'This may not be after 12/31/2026.')
  assert.equal(troubleOf(between, '2027-01-01 05:59:59', moment), '', 'still December 31 in Chicago')
  assert.equal(troubleOf(between, '2027-01-01 06:00:00', moment), 'This may not be after 12/31/2026.')
  assert.equal(troubleOf('', '1900-01-01'), '')
  // The month a limit is in may be chosen, though its first day, which is what is kept, is before the limit.
  const months = "{'min_date': '2026-12-05', 'min_precision': 'months'}"
  assert.deepEqual([troubleOf(months, '2026-12-01'), troubleOf(months, '2026-11-01')], ['', 'This may not be before 12/2026.'])
  const years = "{'max_date': '2026-01-01', 'min_precision': 'years'}"
  assert.deepEqual([troubleOf(years, '2026-05-05'), troubleOf(years, '2027-01-01')], ['', 'This may not be after 2026.'])
  assert.equal(dateTrouble(withOptions(between), { name: 'start', type: 'char' }, { start: '1900-01-01' }, NOW), '')
})

test('an end before its start is told, from either of the two fields', () => {
  const ofStart = withOptions("{'end_date_field': 'stop'}", { widget: 'daterange' })
  const ofStop = { name: 'stop', widget: 'daterange', options: "{'start_date_field': 'start'}" }
  const stop = { name: 'stop', type: 'date' }
  const wrong = 'The end is before the start.'
  const turned = { start: '2026-12-05', stop: '2026-12-04' }
  assert.deepEqual([dateTrouble(ofStart, day, turned), dateTrouble(ofStop, stop, turned)], [wrong, wrong])
  for (const values of [{ start: '2026-12-05', stop: '2026-12-05' }, { start: '2026-12-05', stop: '2026-12-06' }, { start: '2026-12-05', stop: null }, { start: null, stop: '2026-12-05' }, { start: '2026-12-05' }, { stop: '2026-12-05' }, { start: '2026-12-05', stop: '2026-12-01 10:00:00' }]) {
    assert.deepEqual([dateTrouble(ofStart, day, values), dateTrouble(ofStop, stop, values)], ['', ''], JSON.stringify(values))
  }
  assert.equal(dateTrouble({ ...ofStart, widget: 'date' }, day, turned), '')
  // Of two moments only what is shown is held against each other.
  const hours = { start: '2026-12-05 15:00:30', stop: '2026-12-05 15:00:10' }
  const said = (options) => dateTrouble(withOptions(`{'end_date_field': 'stop', ${options}}`, { widget: 'daterange' }), moment, hours)
  assert.deepEqual([said(''), said("'show_date': False"), said("'show_seconds': False"), said("'show_time': False"), said("'min_precision': 'months'")], [wrong, wrong, '', '', ''])
})

test('the other end of a stretch of time is the field the view names, where it names one', () => {
  const named = (options, widget = 'daterange') => otherDateOf(withOptions(options, { widget }))
  assert.deepEqual(named("{'start_date_field': 'begin'}"), { name: 'begin', isStart: true })
  assert.deepEqual(named("{'end_date_field': 'stop'}"), { name: 'stop', isStart: false })
  assert.deepEqual([named(''), named("{'end_date_field': 5}"), named("{'end_date_field': 'start'}"), named("{'end_date_field': 'stop'}", 'date')], [null, null, null, null])
})

test('a day after today is still to come, and today is not, whatever its hour', () => {
  assert.deepEqual(['2026-12-31', '2027-01-01', null, 'two words'].map((value) => isLater(value, day, NOW)), [false, true, false, false])
  assert.deepEqual(['2027-01-01 05:59:59', '2027-01-01 06:00:00'].map((value) => isLater(value, moment, NOW)), [false, true])
})
