// Strata Insight tells which functions ran and in what order (tools/insight): the marks it puts into the code change nothing the code
// does, what waits is told apart from what runs meanwhile, and a loop is one step.
import assert from 'node:assert/strict'
import { mkdtempSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { test } from 'node:test'
import { createContext, runInContext } from 'node:vm'

import { createActions } from '../insight/actions.mjs'
import { createReader } from '../insight/hub.mjs'
import { declaredMethods } from '../insight/functions.mjs'
import { readClientFile } from '../insight/instrument-client.mjs'
import { CHANGES, changedOnce, instrumented } from '../insight/instrument-server.mjs'
import { createPrediction, serverCalls } from '../insight/predict.mjs'
import { listed, serverRecording } from '../insight/steps.mjs'
import { read } from '../lib.mjs'

const { Headers, queueMicrotask } = globalThis
const later = (ms) => new Promise((done) => {
  setTimeout(done, ms)
})

// A page with the runtime in it and nothing else: { page, press(name), told }.
function pretendedPage() {
  const told = []
  const heard = new Map()
  const page = createContext({ performance, setTimeout, queueMicrotask, requestAnimationFrame: (work) => setTimeout(work, 1), Headers, Element: class {}, location: { pathname: '/' }, document: { addEventListener: (name, work) => work() } })
  page.asked = []
  page.fetch = (address, options) => {
    if (address === '/@insight/events') {
      told.push(...JSON.parse(options.body))
    } else {
      page.asked.push({ address, mark: options.headers.get('X-Strata-Insight') })
    }
    return Promise.resolve({ status: 200 })
  }
  page.addEventListener = (name, work) => heard.set(name, [...(heard.get(name) || []), work])
  runInContext(read('tools/insight/browser/runtime.js'), page)
  return {
    page,
    told,
    press(work) {
      heard.get('click').forEach((one) => one({ type: 'click', target: null }))
      return runInContext(work, page)
    },
  }
}
const lineOf = (steps, names) => steps.map((one) => `${'.'.repeat(one.depth)}${one.ask || names.get(one.call)}${one.times > 1 ? ` x${one.times}` : ''}`)

test('what runs after waiting belongs to the function that waited, and to its press', async () => {
  const code = `
    const wait = (ms) => new Promise((done) => { setTimeout(done, ms) })
    function deep() { return 1 }
    async function one() { await wait(20); deep(); return 'one' }
    async function two() { await wait(5); await wait(30); deep(); return 'two' }
    async function fails() { await wait(5); throw new Error('no') }
    async function caught() { try { await fails() } catch { deep() } finally { deep() } }
    async function both() { return [...(await Promise.all([one(), two()])), await caught()] }
    async function asks() { await wait(1); await fetch('/api/x', { method: 'POST' }); deep() }`
  const { code: marked, functions } = readClientFile('client/src/made-up.js', code)
  assert.equal(marked.split('\n').length, code.split('\n').length)
  const { page, press, told } = pretendedPage()
  runInContext(marked.replace(/^ {4}/gmu, ''), page)
  const [first, second] = [press('both()'), later(3).then(() => press('asks()'))] // the second is pressed while the first waits
  assert.deepEqual([...await first], ['one', 'two', undefined])
  await second
  await later(80)
  const actions = createActions()
  actions.hear(told)
  const names = new Map(functions.map((one) => [one.id, one.short]))
  const trees = actions.all().filter((one) => one.kind === 'click').map((one) => lineOf(listed(one.top, { isShown: (id) => names.get(id) !== 'wait' && !names.get(id).endsWith('callback') }), names))
  assert.deepEqual(trees, [['both', '.one', '..deep', '.two', '..deep', '.caught', '..fails', '..deep x2'], ['asks', '.POST /api/x', '.deep']])
  actions.answer({ request: page.asked[0].mark, start: 1, recorded: [9, 0, 0, 5], leftOut: 0 })
  assert.deepEqual(listed(actions.all().at(-1).top).filter((one) => one.ask || one.call === 9).map((one) => [one.depth, Object.keys(one).includes('recording')]), [[1, false], [2, false]])
  assert.equal(page.asked.length, 1)
  assert.match(page.asked[0].mark, /^[a-z0-9]+-\d+$/u)
})

test('every form a function of the client is written in works as before', () => {
  const code = 'const o = { a: (x) => ({ b: x }), get c() { return 3 }, d(x = (y) => y) { return x(4) } }\nclass E { constructor() { this.f = 5 } g = () => this.f }\nconst h = (x) => x ? [1, 2].map((y) => y * x) : null // the end\nfunction i() { return j(); function j() { return 6 } }\nout = [o.a(1).b, o.c, o.d(), new E().g(), h(2), i()]'
  const run = (text) => {
    const page = createContext({ out: null, strataInsight: { enter: () => ({ leave: () => null }) } })
    runInContext(text, page)
    return JSON.stringify(page.out)
  }
  assert.equal(run(readClientFile('client/src/a.js', code).code), run(code))
  assert.equal(run(code), '[1,3,4,5,[2,4],6]')
})

test('an element that listens has its number, and what it calls is known', () => {
  const { code, elements } = readClientFile('client/src/A.vue', '<script>\nexport default { setup: () => ({}) }\n</script>\n<template>\n  <div><button @click.stop="open = false; form.press(node)">x</button><MenuDrop @close="$emit(\'gone\')" /></div>\n</template>\n')
  assert.match(code, new RegExp(`<button data-insight="${elements[0].id}" @click.stop=`, 'u'))
  assert.match(code, /<MenuDrop @close/u) // a component may have no one element to put it on
  assert.deepEqual(elements.map((one) => [one.tag, one.line, one.handlers[0].calls.map((call) => call.emits || call.name)]), [['button', 5, ['press']], ['MenuDrop', 5, ['gone']]])
})

test('a function of the server gets its line, one worked out while compiling none, and no line moves', () => {
  const text = '// What it is for.\n#include "a.h"\n\nint Sum(int One)\n{\n\tconst int Two = One;\n\treturn Two;\n}\nconstexpr int Three()\n{\n\tint Out = 3;\n\treturn Out;\n}\n'
  const { text: made, functions } = instrumented('src/records/A.cpp', text)
  assert.deepEqual(functions.map((one) => [one.name, one.line, one.end]), [['Sum', 4, 8]])
  assert.equal(made.split('\n').length, text.split('\n').length)
  assert.match(made, new RegExp(`\\{ const ::Strata::Insight::FCall StrataInsightCall\\(${functions[0].id}U\\);`, 'u'))
  assert.equal(instrumented('src/crashes/A.cpp', text).text, text) // while a crash is written down nothing else may be done
  for (const [file, change] of Object.entries(CHANGES)) {
    assert.notEqual(change(read(file), file), read(file)) // it throws where the code it leans on has moved
  }
  assert.throws(() => changedOnce('a b a', 'a', 'c', 'x.cpp'), /where it is now/u)
})

test('what the server recorded becomes a tree, and what a loop does again one step', () => {
  const recording = serverRecording(1000)
  recording.add([1, 0, 2, 10, 3, 11, 0, 12])
  recording.add([0, 20, 2, 30, 4, 31, 0, 32, 0, 40, 5, 50]) // as it comes, in pieces
  assert.equal(recording.count, 6)
  const steps = recording.children
  const names = new Map([[1, 'a'], [2, 'b'], [3, 'c'], [4, 'd'], [5, 'e']])
  assert.deepEqual(lineOf(listed(steps), names), ['a', '.b x2', '..c', '..d', '.e'])
  assert.deepEqual(lineOf(listed(steps, { isShown: (id) => id !== 2 }), names), ['a', '.c', '.d', '.e'])
  assert.equal(listed(steps)[1].took, 20)
  assert.equal(listed(steps)[0].took, null) // still at work
  assert.equal(listed(steps, { most: 2 }).length, 2)
})

test('a recording is read as it grows, and removed once it is whole', (context) => {
  const folder = mkdtempSync(join(tmpdir(), 'strata-insight-'))
  context.after(() => rmSync(folder, { recursive: true }))
  const answers = []
  const look = createReader(folder, (one) => answers.push(one))
  const file = join(folder, '1-0.ndjson')
  const first = '{"request":"p-1","method":"GET","path":"/api","start":5}\n[7,0'
  writeFileSync(file, first)
  look()
  look() // nothing new
  writeFileSync(file, `${first},0,3]\n{"done":true,"leftOut":0}\n`)
  look()
  assert.deepEqual(answers.map((one) => [one.request, one.recorded]), [['p-1', []], ['p-1', [7, 0, 0, 3]]])
  assert.deepEqual(readdirSync(folder), [])
})

test('a method is known by the name a button calls it by, wherever its body stands', () => {
  const text = 'struct FOrder : TModel<FOrder>\n{\n\tstatic constexpr auto _name = "sale.order";\n\tSTRATA_METHOD("confirm", Confirm)\n\tvoid Confirm_Implementation();\n};\n'
  assert.deepEqual(declaredMethods(text), [{ name: 'FOrder::Confirm', odoo: 'confirm', model: 'sale.order' }])
})

test('what a press would do is read from the code, a condition marked', () => {
  const lines = ['void A()', '{', '\tB(C());', '\tif (Is())', '\t{', '\t\tD(); // E()', '\t}', '}']
  const calls = serverCalls({ open: 2, end: 8 }, lines)
  assert.deepEqual(calls.map((one) => `${one.maybe ? '?' : ''}${one.name}:${one.line}`), ['C:3', 'B:3', 'Is:4', '?D:6'])
  const one = (id, name, more) => [id, { id, name, file: 'src/a.cpp', layer: 'engine', calls: [], ...more }]
  const functions = new Map([one(1, 'FOrder::A', { odoo: 'confirm', model: 'sale.order', calls }), one(2, 'B'), one(3, 'C'), one(4, 'D', { calls: [{ name: 'A', line: 9 }] }), one(5, 'press', { file: 'client/src/b.js', layer: 'client', knownBy: ['form'] }), one(6, 'press', { file: 'client/src/c.js', layer: 'client', knownBy: ['form'] }), one(7, 'C', { file: 'apps/sale/a.cpp', layer: 'app' })]) // the engine calls no app: only one C can be meant
  const prediction = createPrediction(functions)
  prediction.index()
  const element = { file: 'client/src/a.js', handlers: [{ event: 'click', line: 1, calls: [{ name: 'press', of: 'form' }] }, { event: 'keydown', line: 2, calls: [] }] }
  const steps = prediction.of(element, 'click', { method: 'confirm', model: 'sale.order' }, ['client/src/z.js', 'client/src/b.js'])
  assert.equal(steps[0].call, 5) // the form it stands in
  assert.deepEqual(steps.map((step) => `${'.'.repeat(step.depth)}${step.maybe ? '?' : ''}${step.ask || functions.get(step.call).name}`), ['press', 'sale.order.confirm', '.FOrder::A', '..C', '..B', '..?D', '...FOrder::A']) // D calls A again: said, and not gone through once more
})
