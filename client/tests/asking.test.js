// What a screen asks the server and what it does with the answer: only the newest question's answer counts (newest.js), and a
// small form is busy until its one question is answered (submit-form.js), as is any press that may not be made twice
// (one-at-a-time.js).
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { reactive, ref, toRef } from 'vue'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const { questions } = await import('../src/shared/newest.js')
const { submitForm } = await import('../src/shared/submit-form.js')
const { oneAtATime } = await import('../src/shared/one-at-a-time.js')

test('the answer of the newest question is wanted, no older one, and none once somebody left', () => {
  const asked = questions()
  const first = asked.begin()
  assert.equal(first(), true)
  const second = asked.begin()
  assert.deepEqual([first(), second()], [false, true])
  const others = questions() // of another kind: they say nothing about these
  others.begin()
  assert.equal(second(), true)
  asked.leave()
  assert.deepEqual([first(), second()], [false, false])
  assert.equal(asked.begin()(), true)
})

test('a form is busy until the answer is there, and an older refusal goes when it asks again', async () => {
  const form = reactive({ busy: false, problem: 'That password is wrong.' })
  let answer = null
  const asked = submitForm(form, () => new Promise((done) => {
    answer = done
  }))
  assert.deepEqual({ ...form }, { busy: true, problem: '' })
  answer()
  await asked
  assert.deepEqual({ ...form }, { busy: false, problem: '' })
})

test('a second press while the first is not answered asks nothing', async () => {
  const form = reactive({ busy: false, problem: '' })
  const asked = []
  const work = (name) => () => new Promise((done) => {
    asked.push({ name, done })
  })
  const first = submitForm(form, work('first'))
  await submitForm(form, work('second'))
  assert.deepEqual([asked.map((one) => one.name), form.busy], [['first'], true])
  asked[0].done()
  await first
  const third = submitForm(form, work('third'))
  assert.equal(asked.at(-1).name, 'third')
  asked[1].done()
  await third
})

test('a refusal stands on the form in the words for its code, or in those of the form; what the form does then comes first', async () => {
  const form = reactive({ busy: ref(false), problem: ref('') }) // refs of a screen of its own, as one form
  const refuse = (code) => () => Promise.reject(Object.assign(new Error('The server said no.'), { code }))
  await submitForm(form, refuse('wrong_password'))
  assert.deepEqual([form.busy, form.problem], [false, 'That password is wrong.'])
  await submitForm(form, refuse('another'))
  assert.equal(form.problem, 'The server said no.')
  const seen = []
  await submitForm(form, refuse('wrong_code'), (failure) => {
    seen.push(failure.code, form.busy)
    form.problem = ''
    return 'That backup code is wrong.'
  })
  assert.deepEqual([seen, form.problem, form.busy], [['wrong_code', true], 'That backup code is wrong.', false])
  await submitForm(form, refuse('wrong_code'), () => {})
  assert.match(form.problem, /^That code is not right/u)
})

test('a press while the one before it is not through does nothing, and one after it, or after a failure, does', async () => {
  const shown = reactive({ busy: false })
  const ends = []
  const press = oneAtATime((...given) => new Promise((done, fail) => {
    ends.push({ given, done, fail })
  }), toRef(shown, 'busy'))
  const first = press('a', 1)
  assert.equal(shown.busy, true)
  assert.equal(await press('b'), undefined)
  assert.deepEqual(ends.map((one) => one.given), [['a', 1]])
  ends[0].done('done')
  assert.equal(await first, 'done')
  assert.equal(shown.busy, false)
  const second = press('c')
  ends[1].fail(new Error('no'))
  await assert.rejects(second, /no/u)
  assert.equal(shown.busy, false)
  await oneAtATime(async () => 'without a sign')()
})
