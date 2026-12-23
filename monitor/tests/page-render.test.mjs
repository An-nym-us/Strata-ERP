// Rendered monitor page behavior for Strata sessions, jobs, database connections and connection waits, including absent parts and history gaps.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import test from 'node:test'
import vm from 'node:vm'

const PAGE_SCRIPT = readFileSync(new URL('../page/page.js', import.meta.url), 'utf8')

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
  }

  get textContent() {
    return this.ownText + this.children.map((child) => child.textContent).join('')
  }

  set textContent(value) {
    this.ownText = String(value)
    this.children = []
  }

  get classList() {
    const names = () => new Set(this.className.split(/\s+/).filter(Boolean))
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
    const match = /^\[data-([a-z0-9-]+)\]$/.exec(selector)
    if (!match) {
      return []
    }
    const key = match[1].replace(/-([a-z])/g, (_, letter) => letter.toUpperCase())
    return allNodes(this).filter((node) => Object.hasOwn(node.dataset, key))
  }

  getBoundingClientRect() {
    return { left: 0, top: 0, width: 760, height: 250 }
  }
}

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

// Finds descendants carrying one exact class name.
function nodesWithClass(root, className) {
  return allNodes(root).filter((node) => node.className.split(/\s+/).includes(className))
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
    'charts',
    'detail-extra',
    'extra-title',
    'extra-content',
  ]
  const elements = new Map(ids.map((id) => [id, new FakeElement('div')]))
  elements.get('detail-panel').hidden = true
  elements.get('detail-extra').hidden = true
  const rangeControls = elements.get('range-controls')
  for (const minutes of ['15', '60', '360', '1440']) {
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

// Waits for an in-memory promise chain to update the fake document.
async function waitFor(condition, description) {
  const deadline = Date.now() + 10000
  while (!condition()) {
    if (Date.now() > deadline) {
      throw new Error(`Timed out waiting for ${description}`)
    }
    await new Promise((resolvePromise) => setImmediate(resolvePromise))
  }
}

// Runs a fresh page script in its own context against a fake document, overview and series response.
async function loadPage({ latest, points }) {
  const page = makePageDocument()
  const sandbox = {
    document: page.document,
    window: { location: { assign() {} }, confirm: () => true },
    Element: FakeElement,
    URLSearchParams,
    console,
    setInterval: () => 0,
    fetch: async (path) => {
      if (path === '/api/overview') {
        return {
          ok: true,
          status: 200,
          json: async () => ({
            sources: [
              {
                name: 'erp-1',
                kind: 'strata',
                state: 'live',
                first_seen: '2026-01-01T00:00:00.000Z',
                last_seen: '2026-01-01T00:00:40.000Z',
                last_heard_seconds: 0,
                latest,
                latest_at: '2026-01-01T00:00:40.000Z',
              },
            ],
          }),
        }
      }
      if (String(path).startsWith('/api/series?')) {
        return { ok: true, status: 200, json: async () => ({ points }) }
      }
      throw new Error(`unexpected page fetch: ${path}`)
    },
  }
  vm.runInContext(PAGE_SCRIPT, vm.createContext(sandbox), { filename: 'page.js' })
  await waitFor(() => {
    const status = page.elements.get('refresh-status').textContent
    return status.startsWith('Updated') && page.elements.get('source-grid').children.length === 1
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
  await waitFor(() => nodesWithClass(elements.get('charts'), 'chart-card').length > 0, 'the source charts')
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
  const hit = nodesWithClass(card, 'chart-hit')[0]
  hit.dispatch('pointermove', { clientX, clientY: 80 })
  const tooltip = nodesWithClass(card, 'chart-tooltip')[0]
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
  assert.equal(metrics.get('Sessions'), '41')
  assert.equal(metrics.get('Jobs waiting'), '0')
  assert.equal(metrics.get('Jobs failed'), '0')
  assert.equal(metrics.get('Connections'), '5 / 16')

  await openSourceCharts(elements)
  const charts = chartsByTitle(elements)
  assert.deepEqual([...charts.keys()], [
    'Requests per second',
    'p95 response time by route',
    '4xx and 5xx errors per report',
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
