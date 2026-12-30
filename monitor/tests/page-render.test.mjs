// Rendered monitor page behavior for Strata sessions, jobs, database connections and connection waits, including absent parts and history gaps.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import test from 'node:test'
import vm from 'node:vm'
import { nextTurn, passTurns, waitUntil } from '../../client/tests/waiting.js'

const PAGE_SCRIPT = readFileSync(new URL('../page/page.js', import.meta.url), 'utf8')

// Collects a node and all its descendants in document order.
function allNodes(root) {
  const nodes = []
  const visit = (node) => {
    nodes.push(node)
    for (const child of node.children) {
      visit(child)
    }
  }
  visit(root)
  return nodes
}

// Minimal DOM node with only the APIs page.js uses to build tiles and chart cards.
class FakeElement {
  constructor(tagName, namespace = null) {
    this.tagName = tagName
    this.namespace = namespace
    this.className = ''
    this.children = []
    this.dataset = {}
    this.attributes = new Map()
    this.listeners = new Map()
    this.ownText = ''
    this.hidden = false
    this.disabled = false
    this.tabIndex = -1
    this.box = { left: 0, top: 0, width: 760, height: 250 }
  }

  get textContent() {
    return this.ownText + this.children.map((child) => child.textContent).join('')
  }

  set textContent(value) {
    this.ownText = String(value)
    this.children = []
  }

  get classList() {
    const names = () => new Set(this.className.split(/\s+/u).filter(Boolean))
    return {
      toggle: (name, force) => {
        const current = names()
        const enabled = force === undefined ? !current.has(name) : Boolean(force)
        if (enabled) {
          current.add(name)
        } else {
          current.delete(name)
        }
        this.className = [...current].join(' ')
        return enabled
      },
      contains: (name) => names().has(name),
    }
  }

  append(...nodes) {
    for (const node of nodes) {
      if (typeof node === 'string') {
        this.ownText += node
      } else {
        this.children.push(node)
      }
    }
  }

  replaceChildren(...nodes) {
    this.ownText = ''
    this.children = []
    this.append(...nodes)
  }

  setAttribute(name, value) {
    this.attributes.set(name, String(value))
    if (name === 'class') {
      this.className = String(value)
    }
  }

  getAttribute(name) {
    return this.attributes.get(name) ?? null
  }

  addEventListener(type, listener) {
    const listeners = this.listeners.get(type) ?? []
    listeners.push(listener)
    this.listeners.set(type, listeners)
  }

  dispatch(type, event = {}) {
    for (const listener of this.listeners.get(type) ?? []) {
      listener(event)
    }
  }

  querySelectorAll(selector) {
    const match = /^\[data-([a-z0-9-]+)\]$/u.exec(selector)
    if (!match) {
      return []
    }
    const key = match[1].replace(/-([a-z])/gu, (_, letter) => letter.toUpperCase())
    return allNodes(this).filter((node) => Object.hasOwn(node.dataset, key))
  }

  getBoundingClientRect() {
    return this.box
  }
}

// Finds descendants carrying one exact class name.
function nodesWithClass(root, className) {
  return allNodes(root).filter((node) => node.className.split(/\s+/u).includes(className))
}

// Creates the element ids from index.html and the four history range buttons.
function makePageDocument() {
  const ids = [
    'source-grid',
    'empty-message',
    'refresh-status',
    'detail-panel',
    'detail-kind',
    'detail-title',
    'detail-state',
    'detail-heard',
    'detail-summary',
    'range-controls',
    'remove-source',
    'remove-dialog',
    'remove-question',
    'charts',
    'detail-extra',
    'extra-title',
    'extra-content',
  ]
  const elements = new Map(ids.map((id) => [id, new FakeElement('div')]))
  elements.get('detail-panel').hidden = true
  elements.get('detail-extra').hidden = true
  const rangeControls = elements.get('range-controls')
  for (const minutes of ['15', '60', '360', '1440', '10080', '43200', '129600']) {
    const button = new FakeElement('button')
    button.dataset.minutes = minutes
    button.textContent = `${minutes} min`
    rangeControls.append(button)
  }
  return {
    elements,
    document: {
      getElementById: (id) => elements.get(id) ?? null,
      createElement: (tagName) => new FakeElement(tagName),
      createElementNS: (_namespace, tagName) => new FakeElement(tagName),
    },
  }
}

// Builds one Strata sample, adding only the optional report parts supplied by the caller.
function makeStrataData({ sessions, queued, running, failed, poolInUse, poolSize, waitMs } = {}) {
  const data = {
    host: {
      cpu_percent: 34,
      memory_used_bytes: 1000,
      memory_total_bytes: 4000,
      disk_free_bytes: 5000,
      disk_total_bytes: 9000,
    },
    requests: {
      count: 31,
      errors_4xx: 2,
      errors_5xx: 0,
      window_seconds: 1,
      per_second: 31,
      errors_4xx_per_second: 2,
      errors_5xx_per_second: 0,
      by_route: [{ route: '/web/dataset/call_kw', count: 24, p50_ms: 18.1, p95_ms: 92.4, p99_ms: 180.2 }],
    },
  }
  if (sessions !== undefined) {
    data.sessions_open = sessions
  }
  if (queued !== undefined) {
    data.jobs = { queued, running, failed }
  }
  if (poolInUse !== undefined) {
    data.database = { pool_in_use: poolInUse, pool_size: poolSize, wait_ms_p95: waitMs }
  }
  return data
}

// Lets the page take in every answer that is there already.
const answersIn = () => passTurns(20)

// Runs a fresh page script in its own context against a fake document, overview and series response.
// `asked` gets the range of every history asked for, `clock` tells the time, `ticks` gets what the page does every second.
// `names` are the sources there are, and `pause(path)` is waited for before the page gets an answer already made; one that
// throws is a hub that does not answer.
async function loadPage({ latest, points, asked = [], clock = Date.now, ticks = [], names = ['erp-1'], pause = async () => {} }) {
  const page = makePageDocument()
  const sandbox = {
    document: page.document,
    window: { location: { assign() {} } },
    Element: FakeElement,
    URLSearchParams,
    console,
    Date: new Proxy(Date, { get: (real, name) => (name === 'now' ? clock : real[name]) }),
    setInterval: (tick) => ticks.push(tick),
    fetch: async (path) => {
      if (path === '/api/overview') {
        const sources = names.map((name) => ({
          name,
          kind: 'strata',
          state: 'live',
          first_seen: '2026-01-01T00:00:00.000Z',
          last_seen: '2026-01-01T00:00:40.000Z',
          last_heard_seconds: 0,
          latest,
          latest_at: '2026-01-01T00:00:40.000Z',
        }))
        await pause(path)
        return { ok: true, status: 200, json: async () => ({ sources }) }
      }
      if (path.startsWith('/api/source/')) {
        names.splice(names.indexOf(path.split('/').at(-1)), 1)
        await pause(path)
        return { status: 204 }
      }
      if (String(path).startsWith('/api/series?')) {
        asked.push(Number(new URLSearchParams(path.split('?')[1]).get('minutes')))
        await pause(path)
        return { ok: true, status: 200, json: async () => ({ points }) }
      }
      throw new Error(`unexpected page fetch: ${path}`)
    },
  }
  vm.runInContext(PAGE_SCRIPT, vm.createContext(sandbox), { filename: 'page.js' })
  await waitUntil(() => {
    const status = page.elements.get('refresh-status').textContent
    return status.startsWith('Updated') && page.elements.get('source-grid').children.length === names.length
  }, 'the source overview')
  return page.elements
}

// Reads a source tile's label-to-value map from its definition list.
function tileMetrics(tile) {
  return new Map(
    nodesWithClass(tile, 'metric').map((metric) => [metric.children[0].textContent, metric.children[1].textContent]),
  )
}

// Clicks the only source tile and waits for its chart cards to replace the loading message.
async function openSourceCharts(elements) {
  elements.get('source-grid').children[0].dispatch('click')
  await waitUntil(() => nodesWithClass(elements.get('charts'), 'chart-card').length > 0, 'the source charts')
}

// Maps each chart card's title to the card node.
function chartsByTitle(elements) {
  const cards = nodesWithClass(elements.get('charts'), 'chart-card')
  return new Map(cards.map((card) => [nodesWithClass(card, 'chart-title')[0].textContent, card]))
}

// Reads legend labels in their drawn order.
function legendLabels(card) {
  return nodesWithClass(card, 'legend-label').map((label) => label.textContent)
}

// Hovers one x position in a chart and returns its tooltip series lines.
function hoveredTooltipLines(card, clientX) {
  const [hit] = nodesWithClass(card, 'chart-hit')
  hit.dispatch('pointermove', { clientX, clientY: 80 })
  const [tooltip] = nodesWithClass(card, 'chart-tooltip')
  return nodesWithClass(tooltip, 'chart-tooltip-text').map((line) => line.textContent)
}

test('Strata tiles and charts show sessions, jobs, database connections and p95 connection waits', async () => {
  const first = makeStrataData({ sessions: 36, queued: 1, running: 2, failed: 2, poolInUse: 4, poolSize: 16, waitMs: 8.4 })
  const latest = makeStrataData({ sessions: 41, queued: 0, running: 4, failed: 0, poolInUse: 5, poolSize: 16, waitMs: 12.5 })
  const elements = await loadPage({
    latest,
    points: [
      { taken_at: '2026-01-01T00:00:00.000Z', data: first },
      { taken_at: '2026-01-01T00:00:10.000Z', data: latest },
    ],
  })

  const metrics = tileMetrics(elements.get('source-grid').children[0])
  assert.equal(metrics.get('Requests/s'), '31')
  assert.equal(metrics.get('Errors/s'), '2')
  assert.equal(metrics.get('Sessions'), '41')
  assert.equal(metrics.get('Jobs waiting'), '0')
  assert.equal(metrics.get('Jobs failed'), '0')
  assert.equal(metrics.get('Connections'), '5 / 16')

  await openSourceCharts(elements)
  const charts = chartsByTitle(elements)
  assert.deepEqual([...charts.keys()], [
    'Requests per second',
    'p95 response time by route',
    '4xx and 5xx errors per second',
    'CPU and memory load',
    'Sessions',
    'Jobs',
    'Database connections',
    'Wait for a connection, p95',
  ])
  assert.deepEqual(legendLabels(charts.get('Jobs')), ['Queued', 'Running', 'Failed'])
  assert.deepEqual(legendLabels(charts.get('Database connections')), ['In use', 'Open'])
  assert.deepEqual(hoveredTooltipLines(charts.get('Sessions'), 742), ['Sessions: 41'])
  assert.deepEqual(hoveredTooltipLines(charts.get('Jobs'), 742), ['Queued: 0', 'Running: 4', 'Failed: 0'])
  assert.deepEqual(hoveredTooltipLines(charts.get('Database connections'), 742), ['In use: 5', 'Open: 16'])
  assert.deepEqual(hoveredTooltipLines(charts.get('Wait for a connection, p95'), 742), ['Wait for a connection, p95: 12.5 ms'])
})

test('Strata reports without optional parts still render dashes and empty new charts', async () => {
  const data = makeStrataData()
  const elements = await loadPage({
    latest: data,
    points: [
      { taken_at: '2026-01-01T00:00:00.000Z', data },
      { taken_at: '2026-01-01T00:00:10.000Z', data },
    ],
  })

  const metrics = tileMetrics(elements.get('source-grid').children[0])
  assert.equal(metrics.get('Sessions'), '—')
  assert.equal(metrics.get('Jobs waiting'), '—')
  assert.equal(metrics.get('Jobs failed'), '—')
  assert.equal(metrics.get('Connections'), '—')

  await openSourceCharts(elements)
  const charts = chartsByTitle(elements)
  for (const title of ['Sessions', 'Jobs', 'Database connections', 'Wait for a connection, p95']) {
    assert.ok(charts.has(title), title)
    assert.equal(nodesWithClass(charts.get(title), 'chart-empty')[0]?.textContent, 'No samples in this range yet.', title)
  }
})

test('missing optional values leave gaps in otherwise drawn Strata history charts', async () => {
  const full = { sessions: 36, queued: 1, running: 2, failed: 0, poolInUse: 4, poolSize: 16, waitMs: 8.4 }
  const missing = {}
  const samples = [full, full, missing, full, full].map((values, index) => ({
    taken_at: new Date(Date.UTC(2026, 0, 1, 0, 0, index * 10)).toISOString(),
    data: makeStrataData(values),
  }))
  const elements = await loadPage({ latest: samples[4].data, points: samples })
  await openSourceCharts(elements)
  const charts = chartsByTitle(elements)

  assert.equal(nodesWithClass(charts.get('Sessions'), 'chart-line').length, 2)
  assert.equal(nodesWithClass(charts.get('Jobs'), 'chart-line').length, 6)
  assert.equal(nodesWithClass(charts.get('Database connections'), 'chart-line').length, 4)
  assert.equal(nodesWithClass(charts.get('Wait for a connection, p95'), 'chart-line').length, 2)
  assert.deepEqual(hoveredTooltipLines(charts.get('Sessions'), 742), ['Sessions: 36'])
})

test('a long history is asked for once a minute, a short one more often, and a chosen one at once', async () => {
  let now = Date.UTC(2026, 0, 1)
  const asked = []
  const ticks = []
  const data = makeStrataData()
  const elements = await loadPage({ latest: data, points: [{ taken_at: '2026-01-01T00:00:00.000Z', data }], asked, clock: () => now, ticks })
  // The ranges the page has asked for since the last look.
  const newlyAsked = async () => {
    await answersIn()
    return asked.splice(0)
  }
  // Lets some time pass and the page refresh.
  const pass = async (milliseconds) => {
    now += milliseconds
    ticks[0]()
    return newlyAsked()
  }
  const choose = (minutes) => {
    const button = elements.get('range-controls').children.find((one) => one.dataset.minutes === String(minutes))
    button.closest = () => button
    elements.get('range-controls').dispatch('click', { target: button })
    return newlyAsked()
  }
  assert.deepEqual(await pass(1000), []) // nothing is open
  await openSourceCharts(elements)
  assert.equal((await newlyAsked()).length, 1)
  assert.deepEqual([await choose(15), await pass(0), await pass(1000)], [[15], [15], [15]])
  assert.deepEqual([await choose(60), await pass(9999), await pass(1), await pass(9999)], [[60], [], [60], []])
  assert.deepEqual([await choose(360), await pass(59999), await pass(1), await pass(59999)], [[360], [], [360], []])
  assert.deepEqual([await pass(-3600000), await pass(1000)], [[360], []]) // the clock was set back
  elements.get('source-grid').children[0].dispatch('click') // closed
  elements.get('source-grid').children[0].dispatch('click') // and opened anew
  assert.deepEqual(await newlyAsked(), [360])
})

// Presses "Remove source", then the button of the question with this value ('' for the other one, and for Escape).
function pressRemove(elements, value) {
  const dialog = elements.get('remove-dialog')
  let shown = false
  dialog.showModal = () => {
    shown = true
  }
  elements.get('remove-source').dispatch('click')
  assert.ok(shown, 'it asks first')
  dialog.returnValue = value || dialog.returnValue
  dialog.dispatch('close')
}

test('a source is removed only when the question says so, which names it', async () => {
  const data = makeStrataData()
  const names = ['erp-1']
  const elements = await loadPage({ latest: data, points: [{ taken_at: '2026-01-01T00:00:00.000Z', data }], names })
  await openSourceCharts(elements)
  elements.get('remove-dialog').returnValue = 'remove' // of a question answered before
  pressRemove(elements, '')
  await nextTurn()
  assert.deepEqual([names, elements.get('detail-panel').hidden], [['erp-1'], false])
  assert.equal(elements.get('remove-question').textContent, 'Remove "erp-1" from the monitor and delete its stored history?')
  pressRemove(elements, 'remove')
  await waitUntil(() => names.length === 0 && elements.get('source-grid').children.length === 0, 'the source to go')
})

test('a removed source stays gone, and one opened while it is being removed stays open', async () => {
  const data = makeStrataData()
  const names = ['erp-1', 'erp-2']
  const ticks = []
  const held = []
  let holding = false
  const pause = () => holding && new Promise((resolvePromise) => {
    held.push(resolvePromise)
  })
  const elements = await loadPage({ latest: data, points: [{ taken_at: '2026-01-01T00:00:00.000Z', data }], ticks, names, pause })
  const tiles = () => elements.get('source-grid').children
  await openSourceCharts(elements)
  await answersIn()
  holding = true
  ticks[0]() // the overview is made with both, and comes last
  pressRemove(elements, 'remove')
  await answersIn()
  tiles()[1].dispatch('click')
  held[1]()
  await answersIn()
  assert.deepEqual([tiles().length, elements.get('detail-panel').hidden, elements.get('detail-title').textContent], [1, false, 'erp-2'])
  held[0]()
  await answersIn()
  assert.equal(tiles().length, 1, 'the older overview still named it')
  holding = false
  ticks[0]()
  pressRemove(elements, 'remove')
  await answersIn()
  assert.deepEqual([tiles().length, elements.get('detail-panel').hidden], [0, true])
})

test('a history that cannot be loaded is said only while it is the one wanted', async () => {
  const data = makeStrataData()
  const held = []
  const pause = (path) => path.startsWith('/api/series') && new Promise((_resolve, failed) => {
    held.push(failed)
  })
  const elements = await loadPage({ latest: data, points: [], names: ['erp-1', 'erp-2'], pause })
  const status = () => elements.get('refresh-status').textContent
  const [first, second] = elements.get('source-grid').children
  first.dispatch('click')
  second.dispatch('click') // the first one's history is wanted no more
  held[0](new Error('no answer'))
  await answersIn()
  assert.match(status(), /^Updated/u)
  second.dispatch('click') // closed
  held[1](new Error('no answer'))
  await answersIn()
  assert.match(status(), /^Updated/u)
  first.dispatch('click')
  held[2](new Error('no answer'))
  await answersIn()
  assert.equal(status(), 'Could not load history; retrying every second.')
})

test('the history of a source left meanwhile is not drawn under the one opened since', async () => {
  const data = makeStrataData()
  const held = []
  const pause = (path) => path.startsWith('/api/series') && new Promise((goOn) => {
    held.push(goOn)
  })
  const elements = await loadPage({ latest: data, points: [{ taken_at: '2026-01-01T00:00:00.000Z', data }], names: ['erp-1', 'erp-2'], pause })
  const cards = () => nodesWithClass(elements.get('charts'), 'chart-card').length
  const [first, second] = elements.get('source-grid').children
  first.dispatch('click')
  second.dispatch('click')
  held[0]()
  await answersIn()
  assert.deepEqual([elements.get('detail-title').textContent, cards()], ['erp-2', 0])
  held[1]()
  await waitUntil(() => cards() > 0, 'the history of the second source')
})
