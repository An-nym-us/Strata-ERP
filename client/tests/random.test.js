// Random inputs for the client's readers of outside text: view XML (xml.js, views.js), the Python
// expressions views hold (pyexpr.js) and search conditions (domain.js). Each must give a result or its
// own refusal: never another exception, never a hang. The inputs come from a fixed seed, so a failure
// is the same on every run; STRATA_FUZZ_SEED picks another seed and STRATA_FUZZ_COUNT more inputs.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { Worker } from 'node:worker_threads'

const SEED = Number(process.env.STRATA_FUZZ_SEED || 20261210)
const COUNT = Number(process.env.STRATA_FUZZ_COUNT || 1500)

// A small fast generator of numbers in [0, 1) from a seed (mulberry32).
function generator(seed) {
  let state = seed >>> 0
  return () => {
    state = (state + 0x6d2b79f5) >>> 0
    let mixed = Math.imul(state ^ (state >>> 15), 1 | state)
    mixed ^= mixed + Math.imul(mixed ^ (mixed >>> 7), 61 | mixed)
    return ((mixed ^ (mixed >>> 14)) >>> 0) / 4294967296
  }
}

const XML_SEEDS = [
  `<form string="Sales &amp; more"><sheet><group name="main"><field name="name" placeholder="e.g. &quot;S001&quot;"/><field name='partner_id'/></group>` +
    `<notebook><page string="Lines"><field name="line_ids"><list editable="bottom"><field name="price"/></list></field></page></notebook><p>Thanks &lt;all&gt;</p></sheet></form>`,
  `<list><field name="name"/><field name="amount" sum="Total" column_invisible="state == 'done'"/><field name="state" invisible="1"/></list>`,
  `<search><field name="name"/><filter name="draft" string="Draft" domain="[('state', '=', 'draft')]" domain-json="[[&quot;state&quot;,&quot;=&quot;,&quot;draft&quot;]]"/>` +
    `<filter name="by_state" string="State" context="{'group_by': 'state'}" context-json="{&quot;group_by&quot;:&quot;state:month&quot;}"/></search>`,
  `<?xml version="1.0"?><!-- a comment --><kanban><card><![CDATA[<b>raw</b>]]>&#233;&#x1F600;</card></kanban>`,
]
const EXPR_SEEDS = [
  "state != 'draft'",
  'not active or amount > 100',
  "kind in ('company', 'reseller')",
  "partner_id and (amount >= 10.5 or state not in ['a', \"b\"]) and tag_ids == [1, 2]",
  'nested.inner == 1 and note == None and not False',
]
// Pieces that mean something to the readers, so random text reaches past their first check.
const XML_PIECES = ['<', '>', '/', '/>', '</', '=', '"', "'", '&', ';', '&amp;', '&#', '&#x', '<!--', '-->', '<?', '?>', '<![CDATA[', ']]>', ' ', '\n',
  'field', 'list', 'filter', 'search', 'form', 'name', 'string', 'domain-json', 'context-json', 'group_by', 'invisible', 'column_invisible', '__proto__', 'constructor', 'x', '9', 'é', '\ud83d']
const EXPR_PIECES = ['(', ')', '[', ']', ',', '==', '!=', '<', '>=', 'and', 'or', 'not', 'in', ' ', "'", '"', '\\', '.', '0', '1.5', 'True', 'None', 'state', 'amount', 'partner_id', 'nested.inner', '__proto__', 'constructor']

const pick = (random, list) => list[Math.floor(random() * list.length)]

// A text made by changing a seed a few times, or from pieces alone.
function mutated(random, seeds, pieces) {
  let text = random() < 0.8 ? pick(random, seeds) : ''
  const edits = 1 + Math.floor(random() * 8)
  for (let edit = 0; edit < edits; edit += 1) {
    const at = Math.floor(random() * (text.length + 1))
    const size = Math.floor(random() * 12)
    const kind = random()
    if (kind < 0.4) {
      text = text.slice(0, at) + pick(random, pieces) + text.slice(at)
    } else if (kind < 0.7) {
      text = text.slice(0, at) + text.slice(at + size)
    } else if (kind < 0.9) {
      text = text.slice(0, at) + text.slice(at, at + size).repeat(1 + Math.floor(random() * 4)) + text.slice(at)
    } else {
      text = text.slice(0, at) + String.fromCharCode(Math.floor(random() * 0x10000)) + text.slice(at + 1)
    }
  }
  return text
}

// A JSON value shaped like search conditions, often not quite.
function condition(random, depth = 0) {
  const kind = random()
  if (depth > 3 || kind < 0.2) {
    return pick(random, ['|', '&', '!', 'name', 'ilike', '=', 1, 0, -2.5, true, false, null, '', '__proto__', { length: 2 }, { group_by: 'x' }])
  }
  if (kind < 0.3) {
    return { length: Math.floor(random() * 4), 0: condition(random, depth + 1) }
  }
  const items = []
  const count = Math.floor(random() * 5)
  for (let index = 0; index < count; index += 1) {
    items.push(random() < 0.4 ? [pick(random, ['name', 'state', 'id']), pick(random, ['=', 'ilike', 'in']), condition(random, depth + 2)] : condition(random, depth + 1))
  }
  return items
}

// What some inputs are made of on purpose: nesting deep enough to run a stack out if anything recurses per level.
const DEEP = 100000
const DEEP_XML = [`${'<a>'.repeat(DEEP)}${'</a>'.repeat(DEEP)}`, `<search>${'<filter>'.repeat(DEEP)}${'</filter>'.repeat(DEEP)}</search>`]
const DEEP_EXPR = [`${'('.repeat(DEEP)}1${')'.repeat(DEEP)}`, '['.repeat(DEEP), `${'not '.repeat(DEEP)}1`, `${'1 == '.repeat(DEEP)}1`]

function inputsFor(reader) {
  const random = generator(SEED + reader.length)
  const inputs = []
  for (let index = 0; index < COUNT; index += 1) {
    if (reader === 'domain') {
      inputs.push(JSON.stringify([condition(random), condition(random), pick(random, ['ada', ' ', '', 'x'.repeat(50)])]))
    } else if (reader === 'evaluate' || reader === 'holds') {
      inputs.push(mutated(random, EXPR_SEEDS, EXPR_PIECES))
    } else {
      inputs.push(mutated(random, XML_SEEDS, XML_PIECES))
    }
  }
  if (reader === 'evaluate' || reader === 'holds') {
    inputs.push(...DEEP_EXPR)
  } else if (reader !== 'domain') {
    inputs.push(...DEEP_XML, '&#99999999;', '&#x110000;', '<a></ab', '<a></a', '</')
  }
  return inputs
}

// Runs a reader on its inputs in a worker; a find or an input that takes too long fails the test.
function fuzz(reader, seconds = 20) {
  const inputs = inputsFor(reader)
  return new Promise((resolve, reject) => {
    const worker = new Worker(new URL('./random-worker.js', import.meta.url), { workerData: { reader, inputs } })
    let current = -1
    const finds = []
    const shown = (index) => JSON.stringify(inputs[index].length > 300 ? `${inputs[index].slice(0, 300)}... (${inputs[index].length} characters)` : inputs[index])
    const timer = setTimeout(() => {
      worker.terminate()
      reject(new Error(`${reader} did not finish in ${seconds} s; it was reading input ${current}: ${shown(current)}`))
    }, seconds * 1000)
    worker.on('message', (message) => {
      if (message.start !== undefined) {
        current = message.start
      } else if (message.find !== undefined) {
        finds.push(`${message.error} on input ${message.find}: ${shown(message.find)}`)
      } else if (message.done) {
        clearTimeout(timer)
        resolve(finds)
      }
    })
    worker.on('error', (failure) => {
      clearTimeout(timer)
      reject(new Error(`${reader} stopped its thread on input ${current} (${shown(current)}): ${failure.message}`))
    })
  })
}

for (const reader of ['parseXml', 'unescapeXml', 'views', 'evaluate', 'holds', 'domain']) {
  test(`random inputs: ${reader} gives a result or its own refusal`, async () => {
    const finds = await fuzz(reader)
    assert.deepEqual(finds.slice(0, 5), [], `seed ${SEED}: ${finds.length} find(s)`)
  })
}
