// Strata monitor page: loads the live overview and series APIs, builds safe DOM tiles and draws SVG history charts.
const REFRESH_INTERVAL_MS = 1000
const SVG_NAMESPACE = 'http://www.w3.org/2000/svg'
const SERIES_COLOR_COUNT = 8
const MAX_ROUTE_SERIES = 8
// How old the charts of a range may get before its history is asked for again: a second is a point of 15 minutes, and
// nothing to be seen in a day. The shortest is asked for with every refresh.
const HISTORY_AGE_MS = { 15: 0, 60: 10 * 1000 }
const LONG_HISTORY_AGE_MS = 60 * 1000
const HISTORY_RANGE_LABELS = {
  15: '15 minutes',
  60: '1 hour',
  360: '6 hours',
  1440: '24 hours',
  10080: '7 days',
  43200: '30 days',
  129600: '90 days',
}

const CHART_WIDTH = 760
const CHART_HEIGHT = 250
const CHART_MARGIN = { left: 64, right: 18, top: 18, bottom: 34 }
const PLOT_WIDTH = CHART_WIDTH - CHART_MARGIN.left - CHART_MARGIN.right
const PLOT_HEIGHT = CHART_HEIGHT - CHART_MARGIN.top - CHART_MARGIN.bottom

const compactNumber = new Intl.NumberFormat('en-US', { notation: 'compact', maximumFractionDigits: 1 })
const plainNumber = new Intl.NumberFormat('en-US', { maximumFractionDigits: 2 })

const elements = {
  grid: document.getElementById('source-grid'),
  emptyMessage: document.getElementById('empty-message'),
  refreshStatus: document.getElementById('refresh-status'),
  detailPanel: document.getElementById('detail-panel'),
  detailKind: document.getElementById('detail-kind'),
  detailTitle: document.getElementById('detail-title'),
  detailState: document.getElementById('detail-state'),
  detailHeard: document.getElementById('detail-heard'),
  detailSummary: document.getElementById('detail-summary'),
  rangeControls: document.getElementById('range-controls'),
  removeSource: document.getElementById('remove-source'),
  removeDialog: document.getElementById('remove-dialog'),
  removeQuestion: document.getElementById('remove-question'),
  charts: document.getElementById('charts'),
  detailExtra: document.getElementById('detail-extra'),
  extraTitle: document.getElementById('extra-title'),
  extraContent: document.getElementById('extra-content'),
}

const state = {
  sources: [],
  selected: null,
  minutes: 15,
  seriesPoints: [],
  seriesRequest: 0,
  seriesLoadedAt: null,
  refreshing: false,
  removals: 0,
}

// Creates an HTML element with an optional class and text, never parsing text as markup.
function makeElement(tagName, className = '', text = undefined) {
  const node = document.createElement(tagName)
  if (className) {
    node.className = className
  }
  if (text !== undefined) {
    node.textContent = text
  }
  return node
}

// Creates an SVG element and assigns only attributes, leaving text to textContent on the caller side.
function makeSvg(tagName, attributes = {}) {
  const node = document.createElementNS(SVG_NAMESPACE, tagName)
  for (const [name, value] of Object.entries(attributes)) {
    node.setAttribute(name, String(value))
  }
  return node
}

// Returns a finite numeric value or null so missing measurements become chart gaps.
function numberOrNull(value) {
  return typeof value === 'number' && Number.isFinite(value) ? value : null
}

// Rounds a number for a compact label.
function roundedNumber(value, digits = 1) {
  return Number(value.toFixed(digits))
}

// Formats an integer or decimal count for a tile or table.
function formatNumber(value) {
  const number = numberOrNull(value)
  return number === null ? '—' : plainNumber.format(number)
}

// Formats an already-percent value with a percent sign.
function formatPercentValue(value) {
  const number = numberOrNull(value)
  return number === null ? '—' : `${roundedNumber(number, 1)}%`
}

// Formats bytes with binary units for tiles, axes and tooltips.
function formatBytes(value) {
  const number = numberOrNull(value)
  if (number === null) {
    return '—'
  }
  const units = ['B', 'KiB', 'MiB', 'GiB', 'TiB', 'PiB']
  let scaled = Math.max(0, number)
  let unit = 0
  while (scaled >= 1024 && unit < units.length - 1) {
    scaled /= 1024
    unit += 1
  }
  const digits = scaled >= 100 || unit === 0 ? 0 : scaled >= 10 ? 1 : 2
  return `${roundedNumber(scaled, digits)} ${units[unit]}`
}

// Formats milliseconds, switching to seconds for large response times.
function formatMilliseconds(value) {
  const number = numberOrNull(value)
  if (number === null) {
    return '—'
  }
  if (number >= 1000) {
    return `${roundedNumber(number / 1000, 2)} s`
  }
  return `${roundedNumber(number, 1)} ms`
}

// Formats a duration in seconds into seconds, minutes or hours.
function formatSeconds(value) {
  const number = numberOrNull(value)
  if (number === null) {
    return '—'
  }
  if (number >= 3600) {
    return `${roundedNumber(number / 3600, 1)} h`
  }
  if (number >= 60) {
    return `${roundedNumber(number / 60, 1)} min`
  }
  return `${roundedNumber(number, 1)} s`
}

// Formats a y-axis tick according to the chart's measurement kind.
function formatAxisValue(chart, value) {
  if (chart.format === 'rate') {
    return `${compactNumber.format(value)}/s`
  }
  if (chart.format === 'count') {
    return compactNumber.format(value)
  }
  if (chart.format === 'percent') {
    return `${roundedNumber(value, value >= 10 ? 0 : 1)}%`
  }
  if (chart.format === 'milliseconds') {
    return value >= 1000 ? `${roundedNumber(value / 1000, 1)} s` : `${compactNumber.format(value)} ms`
  }
  if (chart.format === 'seconds') {
    return formatSeconds(value)
  }
  return formatBytes(value)
}

// Formats a tooltip value with a little more precision than its axis tick.
function formatChartValue(chart, value) {
  if (chart.format === 'rate') {
    return `${plainNumber.format(value)} ${chart.rateUnit ?? 'req/s'}`
  }
  if (chart.format === 'count') {
    return plainNumber.format(value)
  }
  if (chart.format === 'percent') {
    return `${roundedNumber(value, 1)}%`
  }
  if (chart.format === 'milliseconds') {
    return formatMilliseconds(value)
  }
  if (chart.format === 'seconds') {
    return formatSeconds(value)
  }
  return formatBytes(value)
}

// Formats a local clock time for status text, axis ticks and tooltip titles.
function formatClock(milliseconds, includeSeconds = false) {
  const date = new Date(milliseconds)
  const hours = String(date.getHours()).padStart(2, '0')
  const minutes = String(date.getMinutes()).padStart(2, '0')
  if (!includeSeconds) {
    return `${hours}:${minutes}`
  }
  return `${hours}:${minutes}:${String(date.getSeconds()).padStart(2, '0')}`
}

// Formats an axis tick at a precision that fits the chart's span, adding the date for multi-day ranges.
function formatAxisTime(milliseconds, span) {
  if (span > 24 * 60 * 60 * 1000) {
    const date = new Date(milliseconds)
    return `${String(date.getMonth() + 1).padStart(2, '0')}-${String(date.getDate()).padStart(2, '0')} ${formatClock(milliseconds)}`
  }
  return formatClock(milliseconds, span <= 60 * 60 * 1000)
}

// Formats a full tooltip timestamp so a point across midnight stays unambiguous.
function formatFullTime(milliseconds) {
  const date = new Date(milliseconds)
  const day = String(date.getDate()).padStart(2, '0')
  const month = String(date.getMonth() + 1).padStart(2, '0')
  return `${date.getFullYear()}-${month}-${day} ${formatClock(milliseconds, true)}`
}

// Maps an API state to a known value, treating anything unexpected as silent instead of trusting markup.
function safeState(source) {
  return ['live', 'late', 'silent'].includes(source?.state) ? source.state : 'silent'
}

// Describes how long ago a source was last heard, or that it was never heard.
function heardText(seconds) {
  return seconds === null || seconds === undefined ? 'never heard' : `last heard ${seconds} s ago`
}

// Names the two source kinds for tiles and detail headings.
function kindText(kind) {
  return kind === 'postgres' ? 'PostgreSQL server' : 'Strata server'
}

// Sums numeric values in a state or wait-event object.
function sumValues(values) {
  let total = 0
  for (const value of Object.values(values ?? {})) {
    if (Number.isFinite(value)) {
      total += value
    }
  }
  return total
}

// Finds the slowest route p95 in the latest report, or null when the report has no routes.
function worstRouteP95(requests) {
  let worst = null
  for (const route of requests?.by_route ?? []) {
    if (Number.isFinite(route?.p95_ms) && (worst === null || route.p95_ms > worst)) {
      worst = route.p95_ms
    }
  }
  return worst
}

// Formats database pool use as connections in use over connections open, or a dash when absent.
function formatConnections(database) {
  return database ? `${formatNumber(database.pool_in_use)} / ${formatNumber(database.pool_size)}` : '—'
}

// Returns the small set of latest numbers shown on a source tile.
function sourceMetrics(source) {
  const latest = source.latest ?? {}
  if (source.kind === 'postgres') {
    return [
      ['Connections', formatNumber(sumValues(latest.connections?.by_state))],
      ['Cache hit', latest.cache_hit_ratio === null || latest.cache_hit_ratio === undefined ? '—' : formatPercentValue(latest.cache_hit_ratio * 100)],
      ['Oldest txn', formatSeconds(latest.oldest_transaction_seconds)],
      ['Waiting locks', formatNumber(latest.waiting_locks)],
      ['Size', formatBytes(latest.database_size_bytes)],
    ]
  }
  const {requests} = latest
  const errors4xx = numberOrNull(requests?.errors_4xx_per_second)
  const errors5xx = numberOrNull(requests?.errors_5xx_per_second)
  const errorsPerSecond = errors4xx === null && errors5xx === null ? null : (errors4xx ?? 0) + (errors5xx ?? 0)
  const memory = latest.host?.memory_total_bytes > 0 ? (latest.host.memory_used_bytes / latest.host.memory_total_bytes) * 100 : null
  return [
    ['Requests/s', formatNumber(requests?.per_second)],
    ['Worst p95', formatMilliseconds(worstRouteP95(requests))],
    ['Errors/s', errorsPerSecond === null ? '—' : formatNumber(errorsPerSecond)],
    ['CPU', formatPercentValue(latest.host?.cpu_percent)],
    ['Memory', formatPercentValue(memory)],
    ['Sessions', formatNumber(latest.sessions_open)],
    ['Jobs waiting', formatNumber(latest.jobs?.queued)],
    ['Jobs failed', formatNumber(latest.jobs?.failed)],
    ['Connections', formatConnections(latest.database)],
  ]
}

// Sets the state badge's class and word, keeping colour accompanied by text.
function fillStateBadge(badge, stateName) {
  badge.className = `state-badge state-${stateName}`
  badge.replaceChildren(makeElement('span', 'state-dot'), makeElement('span', 'state-word', stateName))
}

// Builds points for one named line by reading a numeric accessor from every stored sample.
function buildSeries(name, samples, readValue) {
  return {
    name,
    points: samples.map((sample) => {
      const time = Date.parse(sample.taken_at)
      return {
        time,
        value: Number.isFinite(time) ? numberOrNull(readValue(sample.data ?? {})) : null,
      }
    }),
  }
}

// Builds the Strata charts: request rate, route p95s, errors, host load, sessions, jobs, database connections and connection waits.
function buildStrataCharts(samples) {
  const routeCounts = new Map()
  for (const sample of samples) {
    for (const route of sample.data?.requests?.by_route ?? []) {
      routeCounts.set(route.route, (routeCounts.get(route.route) ?? 0) + (Number(route.count) || 0))
    }
  }
  const routes = [...routeCounts.entries()]
    .sort((left, right) => right[1] - left[1])
    .slice(0, MAX_ROUTE_SERIES)
    .map(([route]) => route)
  const routeSeries = routes.map((route) =>
    buildSeries(route, samples, (data) => data.requests?.by_route?.find((entry) => entry.route === route)?.p95_ms),
  )
  return [
    {
      title: 'Requests per second',
      format: 'rate',
      series: [buildSeries('Requests per second', samples, (data) => data.requests?.per_second)],
    },
    { title: 'p95 response time by route', format: 'milliseconds', series: routeSeries },
    {
      title: '4xx and 5xx errors per second',
      format: 'rate',
      rateUnit: 'errors/s',
      series: [
        buildSeries('4xx errors', samples, (data) => data.requests?.errors_4xx_per_second),
        buildSeries('5xx errors', samples, (data) => data.requests?.errors_5xx_per_second),
      ],
    },
    {
      title: 'CPU and memory load',
      format: 'percent',
      percent: true,
      series: [
        buildSeries('CPU used', samples, (data) => data.host?.cpu_percent),
        buildSeries('Memory used', samples, (data) => {
          const {host} = data
          return host && host.memory_total_bytes > 0 ? (host.memory_used_bytes / host.memory_total_bytes) * 100 : null
        }),
      ],
    },
    {
      title: 'Sessions',
      format: 'count',
      series: [buildSeries('Sessions', samples, (data) => data.sessions_open)],
    },
    {
      title: 'Jobs',
      format: 'count',
      series: [
        buildSeries('Queued', samples, (data) => data.jobs?.queued),
        buildSeries('Running', samples, (data) => data.jobs?.running),
        buildSeries('Failed', samples, (data) => data.jobs?.failed),
      ],
    },
    {
      title: 'Database connections',
      format: 'count',
      series: [
        buildSeries('In use', samples, (data) => data.database?.pool_in_use),
        buildSeries('Open', samples, (data) => data.database?.pool_size),
      ],
    },
    {
      title: 'Wait for a connection, p95',
      format: 'milliseconds',
      series: [buildSeries('Wait for a connection, p95', samples, (data) => data.database?.wait_ms_p95)],
    },
  ]
}

// Builds the PostgreSQL charts: connections, cache, transaction age, locks, lag and size.
function buildPostgresCharts(samples) {
  const states = new Set()
  for (const sample of samples) {
    for (const stateName of Object.keys(sample.data?.connections?.by_state ?? {})) {
      states.add(stateName)
    }
  }
  const connectionSeries = [...states].sort().map((stateName) =>
    buildSeries(stateName, samples, (data) => {
      const counts = data.connections?.by_state
      if (!counts) {
        return null
      }
      return Object.hasOwn(counts, stateName) ? counts[stateName] : 0
    }),
  )
  return [
    { title: 'Connections by state', format: 'count', series: connectionSeries },
    {
      title: 'Cache hit ratio',
      format: 'percent',
      percent: true,
      series: [buildSeries('Cache hit ratio', samples, (data) => (data.cache_hit_ratio === null || data.cache_hit_ratio === undefined ? null : data.cache_hit_ratio * 100))],
    },
    {
      title: 'Oldest transaction age',
      format: 'seconds',
      series: [buildSeries('Oldest transaction', samples, (data) => data.oldest_transaction_seconds)],
    },
    {
      title: 'Waiting locks',
      format: 'count',
      series: [buildSeries('Waiting locks', samples, (data) => data.waiting_locks)],
    },
    {
      title: 'Replication lag',
      format: 'seconds',
      series: [buildSeries('Replication lag', samples, (data) => data.replication_lag_seconds)],
    },
    {
      title: 'Database size',
      format: 'bytes',
      series: [buildSeries('Database size', samples, (data) => data.database_size_bytes)],
    },
  ]
}

// Chooses the chart list for a source kind.
function buildCharts(source, samples) {
  return source.kind === 'postgres' ? buildPostgresCharts(samples) : buildStrataCharts(samples)
}

// Says whether a series has at least one measured point in the range.
function hasFiniteValue(series) {
  return series.points.some((point) => Number.isFinite(point.value))
}

// Rounds a positive maximum up to a readable 1, 2, 2.5, 5 or 10 times a power of ten.
function niceCeiling(value) {
  if (!(value > 0)) {
    return 1
  }
  const exponent = Math.floor(Math.log10(value))
  const power = 10 ** exponent
  const fraction = value / power
  const nice = fraction <= 1 ? 1 : fraction <= 2 ? 2 : fraction <= 2.5 ? 2.5 : fraction <= 5 ? 5 : 10
  return nice * power
}

// Collects all finite y values in a chart to choose its single vertical axis.
function finiteChartValues(chart) {
  const values = []
  for (const series of chart.series) {
    for (const point of series.points) {
      if (Number.isFinite(point.value)) {
        values.push(point.value)
      }
    }
  }
  return values
}

// Chooses the chart's top y value, keeping percentage charts at least 0 to 100.
function chartMaximum(chart) {
  const values = finiteChartValues(chart)
  let maximum = values.length ? Math.max(...values) : 1
  if (chart.percent) {
    maximum = Math.max(100, maximum)
  }
  return niceCeiling(maximum)
}

// Finds the sorted distinct timestamps that have a measured value on at least one line.
function chartTimeDomain(chart) {
  const times = new Set()
  for (const series of chart.series) {
    for (const point of series.points) {
      if (Number.isFinite(point.time) && Number.isFinite(point.value)) {
        times.add(point.time)
      }
    }
  }
  const sorted = [...times].sort((left, right) => left - right)
  return { times: sorted, min: sorted[0] ?? 0, max: sorted[sorted.length - 1] ?? 0, span: (sorted[sorted.length - 1] ?? 0) - (sorted[0] ?? 0) }
}

// Builds x/y mapping functions from the chart's domain and single vertical-axis maximum.
function makeChartScales(domain, maximum) {
  return {
    domain,
    x(time) {
      if (domain.span <= 0) {
        return CHART_MARGIN.left + (PLOT_WIDTH / 2)
      }
      return CHART_MARGIN.left + (((time - domain.min) / domain.span) * PLOT_WIDTH)
    },
    y(value) {
      const ratio = Math.min(1, Math.max(0, value / maximum))
      return CHART_MARGIN.top + (PLOT_HEIGHT * (1 - ratio))
    },
  }
}

// Draws the faint grid, left y-axis tick labels and bottom time labels.
function drawChartGrid(svg, chart, scales, maximum) {
  const yTicks = 4
  for (let tick = 0; tick <= yTicks; tick += 1) {
    const value = maximum * ((yTicks - tick) / yTicks)
    const y = CHART_MARGIN.top + ((tick / yTicks) * PLOT_HEIGHT)
    const label = makeSvg('text', { class: 'chart-axis-label', x: CHART_MARGIN.left - 8, y: y + 4, 'text-anchor': 'end' })
    label.textContent = formatAxisValue(chart, value)
    svg.append(makeSvg('line', { class: 'chart-grid', x1: CHART_MARGIN.left, y1: y, x2: CHART_MARGIN.left + PLOT_WIDTH, y2: y }), label)
  }
  if (scales.domain.span <= 0) {
    const x = CHART_MARGIN.left + (PLOT_WIDTH / 2)
    const label = makeSvg('text', { class: 'chart-axis-label', x, y: CHART_MARGIN.top + PLOT_HEIGHT + 20, 'text-anchor': 'middle' })
    label.textContent = formatAxisTime(scales.domain.min, scales.domain.span)
    svg.append(label)
    return
  }
  for (let tick = 0; tick <= 3; tick += 1) {
    const time = scales.domain.min + ((scales.domain.span * tick) / 3)
    const x = CHART_MARGIN.left + ((tick / 3) * PLOT_WIDTH)
    const anchor = tick === 0 ? 'start' : tick === 3 ? 'end' : 'middle'
    const label = makeSvg('text', { class: 'chart-axis-label', x, y: CHART_MARGIN.top + PLOT_HEIGHT + 20, 'text-anchor': anchor })
    label.textContent = formatAxisTime(time, scales.domain.span)
    svg.append(makeSvg('line', { class: 'chart-grid', x1: x, y1: CHART_MARGIN.top, x2: x, y2: CHART_MARGIN.top + PLOT_HEIGHT }), label)
  }
}

// Draws one line as 2px paths per contiguous finite run, with dots for lone measurements.
function drawSeriesLine(svg, series, seriesIndex, scales) {
  const colorIndex = seriesIndex % SERIES_COLOR_COUNT
  let run = []
  const flushRun = () => {
    if (run.length === 1) {
      svg.append(makeSvg('circle', { class: `chart-point series-fill-${colorIndex}`, cx: run[0].x, cy: run[0].y, r: 3 }))
    } else if (run.length > 1) {
      const path = run.map((point, index) => `${index === 0 ? 'M' : 'L'}${point.x.toFixed(2)} ${point.y.toFixed(2)}`).join(' ')
      svg.append(makeSvg('path', { class: `chart-line series-stroke-${colorIndex}`, d: path, 'stroke-width': 2, 'vector-effect': 'non-scaling-stroke' }))
    }
    run = []
  }
  for (const point of series.points) {
    if (Number.isFinite(point.value)) {
      run.push({ x: scales.x(point.time), y: scales.y(point.value) })
    } else {
      flushRun()
    }
  }
  flushRun()
}

// Binary-searches a sorted list of timestamps for the one nearest a target time.
function nearestTimestamp(times, target) {
  let low = 0
  let high = times.length - 1
  while (low < high) {
    const middle = Math.floor((low + high) / 2)
    if (times[middle] < target) {
      low = middle + 1
    } else {
      high = middle
    }
  }
  if (low === 0) {
    return times[0]
  }
  const before = times[low - 1]
  const after = times[low]
  return target - before <= after - target ? before : after
}

// Finds a series point with exactly the hovered timestamp, returning null across a gap.
function pointAtTime(points, target) {
  let low = 0
  let high = points.length - 1
  while (low <= high) {
    const middle = Math.floor((low + high) / 2)
    if (points[middle].time === target) {
      return points[middle]
    }
    if (points[middle].time < target) {
      low = middle + 1
    } else {
      high = middle - 1
    }
  }
  return null
}

// Shows the SVG tooltip box and lines at a clamped position near the hovered point.
function showChartTooltip(hover, lines, xView, viewY) {
  const {tooltip} = hover
  tooltip.replaceChildren()
  const displayLines = lines.map((line) => (line.length > 56 ? `${line.slice(0, 55)}…` : line))
  const width = Math.min(360, Math.max(170, (Math.max(...displayLines.map((line) => line.length)) * 6.3) + 22))
  const height = (displayLines.length * 16) + 16
  let boxX = xView + 14
  if (boxX + width > CHART_WIDTH - 6) {
    boxX = xView - width - 14
  }
  boxX = Math.max(6, Math.min(boxX, CHART_WIDTH - width - 6))
  const boxY = Math.max(6, Math.min(viewY - (height / 2), CHART_HEIGHT - height - 6))
  tooltip.append(makeSvg('rect', { class: 'chart-tooltip-box', x: boxX, y: boxY, width, height, rx: 6, ry: 6 }))
  displayLines.forEach((line, index) => {
    const text = makeSvg('text', { class: index === 0 ? 'chart-tooltip-title' : 'chart-tooltip-text', x: boxX + 10, y: boxY + 18 + (index * 16) })
    text.textContent = line
    tooltip.append(text)
  })
  tooltip.setAttribute('visibility', 'visible')
}

// Moves the guide, series markers and tooltip to the nearest stored time under the pointer.
function updateChartHover(hover, event) {
  const bounds = hover.svg.getBoundingClientRect()
  if (!bounds.width || !bounds.height) {
    return
  }
  const viewX = Math.min(Math.max(((event.clientX - bounds.left) / bounds.width) * CHART_WIDTH, CHART_MARGIN.left), CHART_MARGIN.left + PLOT_WIDTH)
  const viewY = Math.min(Math.max(((event.clientY - bounds.top) / bounds.height) * CHART_HEIGHT, CHART_MARGIN.top), CHART_MARGIN.top + PLOT_HEIGHT)
  const {domain} = hover.scales
  const target = domain.span > 0 ? domain.min + (((viewX - CHART_MARGIN.left) / PLOT_WIDTH) * domain.span) : domain.min
  const time = nearestTimestamp(domain.times, target)
  const guideX = hover.scales.x(time)
  hover.guide.setAttribute('x1', guideX)
  hover.guide.setAttribute('x2', guideX)
  hover.guide.setAttribute('visibility', 'visible')
  const lines = [formatFullTime(time)]
  hover.chart.series.forEach((series, index) => {
    const point = pointAtTime(series.points, time)
    const value = point && Number.isFinite(point.value) ? point.value : null
    const marker = hover.markers[index]
    if (value === null) {
      marker.setAttribute('visibility', 'hidden')
    } else {
      marker.setAttribute('cx', hover.scales.x(time))
      marker.setAttribute('cy', hover.scales.y(value))
      marker.setAttribute('visibility', 'visible')
    }
    const label = series.name.length > 38 ? `${series.name.slice(0, 37)}…` : series.name
    lines.push(`${label}: ${value === null ? '—' : formatChartValue(hover.chart, value)}`)
  })
  showChartTooltip(hover, lines, guideX, viewY)
}

// Hides the guide, markers and tooltip when the pointer leaves the plot.
function hideChartHover(hover) {
  hover.guide.setAttribute('visibility', 'hidden')
  hover.tooltip.setAttribute('visibility', 'hidden')
  for (const marker of hover.markers) {
    marker.setAttribute('visibility', 'hidden')
  }
}

// Adds an invisible plot-wide hit area, guides, markers and tooltip for pointer exploration.
function addChartHover(svg, chart, scales) {
  const guide = makeSvg('line', { class: 'chart-guide', x1: 0, y1: CHART_MARGIN.top, x2: 0, y2: CHART_MARGIN.top + PLOT_HEIGHT, visibility: 'hidden' })
  svg.append(guide)
  const markers = chart.series.map((_, index) => {
    const marker = makeSvg('circle', { class: `chart-marker series-fill-${index % SERIES_COLOR_COUNT}`, r: 4, visibility: 'hidden' })
    svg.append(marker)
    return marker
  })
  const hit = makeSvg('rect', { class: 'chart-hit', x: CHART_MARGIN.left, y: CHART_MARGIN.top, width: PLOT_WIDTH, height: PLOT_HEIGHT })
  svg.append(hit)
  const tooltip = makeSvg('g', { class: 'chart-tooltip', visibility: 'hidden' })
  svg.append(tooltip)
  const hover = { svg, chart, scales, guide, markers, tooltip }
  hit.addEventListener('pointermove', (event) => updateChartHover(hover, event))
  hit.addEventListener('pointerleave', () => hideChartHover(hover))
}

// Draws one complete SVG chart: grid, all lines, then hover helpers on top.
function drawChart(svg, chart) {
  const maximum = chartMaximum(chart)
  const scales = makeChartScales(chartTimeDomain(chart), maximum)
  drawChartGrid(svg, chart, scales, maximum)
  chart.series.forEach((series, index) => drawSeriesLine(svg, series, index, scales))
  addChartHover(svg, chart, scales)
}

// Builds one chart card, including its legend only when two or more lines have data.
function createChartCard(chart) {
  const series = chart.series.filter(hasFiniteValue)
  const card = makeElement('article', 'chart-card')
  card.append(makeElement('h3', 'chart-title', chart.title))
  if (series.length === 0) {
    card.append(makeElement('p', 'chart-empty', 'No samples in this range yet.'))
    return card
  }
  if (series.length >= 2) {
    const legend = makeElement('div', 'chart-legend')
    series.forEach((entry, index) => {
      const item = makeElement('span', 'legend-item')
      const swatch = makeElement('span', `legend-swatch series-swatch-${index % SERIES_COLOR_COUNT}`)
      swatch.setAttribute('aria-hidden', 'true')
      item.append(swatch, makeElement('span', 'legend-label', entry.name))
      legend.append(item)
    })
    card.append(legend)
  }
  const plot = makeElement('div', 'chart-plot')
  const svg = makeSvg('svg', { class: 'chart-svg', viewBox: `0 0 ${CHART_WIDTH} ${CHART_HEIGHT}`, role: 'img', 'aria-label': chart.title })
  drawChart(svg, { ...chart, series })
  plot.append(svg)
  card.append(plot)
  return card
}

// Replaces the chart grid with the built chart cards.
function renderCharts(charts) {
  elements.charts.replaceChildren(...charts.map(createChartCard))
}

// Builds a simple text-only data table for routes or permitted pg_stat_statements texts.
function buildTable(headers, rows) {
  const table = makeElement('table', 'data-table')
  const head = makeElement('thead')
  const headRow = makeElement('tr')
  for (const heading of headers) {
    headRow.append(makeElement('th', '', heading))
  }
  head.append(headRow)
  const body = makeElement('tbody')
  for (const row of rows) {
    const rowNode = makeElement('tr')
    for (const cell of row) {
      rowNode.append(makeElement('td', '', cell))
    }
    body.append(rowNode)
  }
  table.append(head, body)
  return table
}

// Shows recent routes for Strata or slowest permitted statements for PostgreSQL beneath the charts.
function renderExtra(source) {
  const {latest} = source
  if (!latest) {
    elements.detailExtra.hidden = true
    elements.extraContent.replaceChildren()
    return
  }
  elements.detailExtra.hidden = false
  if (source.kind === 'strata') {
    const routes = Array.isArray(latest.requests?.by_route) ? [...latest.requests.by_route].sort((left, right) => right.count - left.count) : []
    elements.extraTitle.textContent = 'Routes in the latest report'
    if (!routes.length) {
      elements.extraContent.replaceChildren(makeElement('p', 'extra-message', 'No route data in the latest report.'))
      return
    }
    const rows = routes.map((route) => [route.route, formatNumber(route.count), formatMilliseconds(route.p50_ms), formatMilliseconds(route.p95_ms), formatMilliseconds(route.p99_ms)])
    elements.extraContent.replaceChildren(buildTable(['Route', 'Count', 'p50', 'p95', 'p99'], rows))
    return
  }
  elements.extraTitle.textContent = 'Slowest permitted statements'
  if (latest.statements_available === false) {
    elements.extraContent.replaceChildren(makeElement('p', 'extra-message', 'pg_stat_statements is not installed in the watched database.'))
    return
  }
  const statements = Array.isArray(latest.statements) ? latest.statements : []
  if (!statements.length) {
    elements.extraContent.replaceChildren(makeElement('p', 'extra-message', 'No permitted statements recorded yet.'))
    return
  }
  const rows = statements.map((statement) => [statement.text, formatNumber(statement.calls), formatMilliseconds(statement.mean_time_ms), formatMilliseconds(statement.total_time_ms)])
  elements.extraContent.replaceChildren(buildTable(['Statement text (first 300 characters)', 'Calls', 'Mean', 'Total'], rows))
}

// Updates the refresh status pill, optionally in its error style.
function setStatus(text, isError = false) {
  elements.refreshStatus.textContent = text
  elements.refreshStatus.className = isError ? 'refresh-status error' : 'refresh-status'
}

// Finds the selected source in the current overview.
function selectedSource() {
  if (!state.selected) {
    return null
  }
  return state.sources.find((source) => source.name === state.selected.name && source.kind === state.selected.kind) ?? null
}

// Updates selected/aria states on existing tiles without rebuilding them during a click.
function updateSelectedTileClasses() {
  for (const tile of elements.grid.children) {
    const selected = state.selected?.name === tile.dataset.sourceName && state.selected?.kind === tile.dataset.sourceKind
    tile.classList.toggle('selected', selected)
    tile.setAttribute('aria-pressed', selected ? 'true' : 'false')
  }
}

// Updates the range buttons' pressed state to match the chosen history span.
function updateRangeButtons() {
  for (const button of elements.rangeControls.querySelectorAll('[data-minutes]')) {
    button.setAttribute('aria-pressed', button.dataset.minutes === String(state.minutes) ? 'true' : 'false')
  }
}

// Writes the selected source's name, kind, state and last-heard time into the detail header.
function syncDetailHeader(source) {
  elements.detailKind.textContent = kindText(source.kind)
  elements.detailTitle.textContent = source.name
  fillStateBadge(elements.detailState, safeState(source))
  elements.detailHeard.textContent = heardText(source.last_heard_seconds)
}

// Describes the selected history window in the detail summary line.
function updateDetailSummary() {
  const label = HISTORY_RANGE_LABELS[state.minutes] ?? `${state.minutes} minutes`
  elements.detailSummary.textContent = `Charts show the last ${label}. Hover a chart for exact values.`
}

// Closes the detail panel and discards its stale request and charts.
function closeDetail() {
  state.selected = null
  state.seriesRequest += 1
  state.seriesPoints = []
  state.seriesLoadedAt = null
  elements.detailPanel.hidden = true
  elements.detailTitle.textContent = ''
  elements.detailKind.textContent = ''
  elements.detailHeard.textContent = ''
  elements.charts.replaceChildren()
  elements.detailExtra.hidden = true
  elements.extraContent.replaceChildren()
  elements.removeSource.disabled = false
  updateSelectedTileClasses()
}

// Fetches JSON and turns a non-success response into a concise error without showing server text in the page.
async function fetchJson(path) {
  const response = await fetch(path, { cache: 'no-store' })
  if (response.status === 401) {
    window.location.assign('/login') // the session is over: log in again
    throw new Error('not logged in')
  }
  if (!response.ok) {
    throw new Error(`request failed with status ${response.status}`)
  }
  return response.json()
}

// Takes in the points of the open source and draws them.
function showSeries(points) {
  state.seriesPoints = Array.isArray(points) ? points : []
  state.seriesLoadedAt = Date.now()
  const current = selectedSource()
  if (current) {
    renderCharts(buildCharts(current, state.seriesPoints))
    renderExtra(current)
  }
}

// Fetches the selected source's points and redraws. Of a source or a range somebody left meanwhile neither the points nor a
// failure is taken in: whoever opens, closes or asks again makes a new seriesRequest.
async function refreshSelectedSeries() {
  const {selected} = state
  if (!selected) {
    return
  }
  state.seriesRequest += 1
  const requestId = state.seriesRequest
  const isWanted = () => requestId === state.seriesRequest
  const query = new URLSearchParams({ source: selected.name, kind: selected.kind, minutes: String(state.minutes) })
  try {
    const { points } = await fetchJson(`/api/series?${query.toString()}`)
    if (isWanted()) {
      showSeries(points)
    }
  } catch (error) {
    if (isWanted()) {
      throw error
    }
  }
}

// Whether the open panel's history is old enough to be asked for again; a time to come means that the clock was set back.
function isHistoryDue() {
  const age = Date.now() - state.seriesLoadedAt
  return state.seriesLoadedAt === null || age < 0 || age >= (HISTORY_AGE_MS[state.minutes] ?? LONG_HISTORY_AGE_MS)
}

// Runs a series refresh from a user action and reports failure without discarding the open panel.
async function loadSelectedSeriesSafely() {
  try {
    await refreshSelectedSeries()
  } catch (error) {
    setStatus('Could not load history; retrying every second.', true)
    console.error(error)
  }
}

// Opens one source's detail panel, or closes it when its tile is selected again.
function toggleSourceSelection(source) {
  if (state.selected?.name === source.name && state.selected?.kind === source.kind) {
    closeDetail()
    return
  }
  state.selected = { name: source.name, kind: source.kind }
  state.seriesRequest += 1
  state.seriesPoints = []
  state.seriesLoadedAt = null
  elements.detailPanel.hidden = false
  elements.removeSource.disabled = false
  syncDetailHeader(source)
  updateDetailSummary()
  updateRangeButtons()
  updateSelectedTileClasses()
  elements.charts.replaceChildren(makeElement('p', 'chart-empty', 'Loading history…'))
  elements.detailExtra.hidden = true
  elements.extraContent.replaceChildren()
  void loadSelectedSeriesSafely()
}

// Builds one keyboard-accessible source tile from overview data.
function createSourceTile(source) {
  const stateName = safeState(source)
  const selected = state.selected?.name === source.name && state.selected?.kind === source.kind
  const tile = makeElement('article', `source-tile tile-${stateName}${selected ? ' selected' : ''}`)
  tile.tabIndex = 0
  tile.dataset.sourceName = source.name
  tile.dataset.sourceKind = source.kind
  tile.setAttribute('role', 'button')
  tile.setAttribute('aria-pressed', selected ? 'true' : 'false')
  tile.setAttribute('aria-label', `${source.name}, ${kindText(source.kind)}, ${stateName}. Open history charts.`)

  const header = makeElement('div', 'tile-header')
  const titleBox = makeElement('div')
  titleBox.append(makeElement('h2', 'tile-name', source.name), makeElement('p', 'tile-kind', kindText(source.kind)))
  const badge = makeElement('span')
  fillStateBadge(badge, stateName)
  header.append(titleBox, badge)

  const metrics = makeElement('dl', 'tile-metrics')
  for (const [label, value] of sourceMetrics(source)) {
    const metric = makeElement('div', 'metric')
    metric.append(makeElement('dt', '', label), makeElement('dd', '', value))
    metrics.append(metric)
  }
  tile.append(header, makeElement('p', 'last-heard', heardText(source.last_heard_seconds)), metrics)
  const activate = () => toggleSourceSelection(source)
  tile.addEventListener('click', activate)
  tile.addEventListener('keydown', (event) => {
    if (event.key === 'Enter' || event.key === ' ') {
      event.preventDefault()
      activate()
    }
  })
  return tile
}

// Rebuilds the source grid from the latest overview and handles the empty state.
function renderSources() {
  elements.grid.replaceChildren(...state.sources.map(createSourceTile))
  const empty = state.sources.length === 0
  elements.emptyMessage.hidden = !empty
  elements.emptyMessage.textContent = 'No sources yet. Start a Strata server, fake-strata or a watched PostgreSQL server.'
}

// Fetches overview first, then refreshes the open series.
async function refreshOverviewAndSeries() {
  try {
    const { removals } = state
    const overview = await fetchJson('/api/overview')
    if (removals !== state.removals) {
      return // it was asked for before a source was removed, and may still name that one
    }
    state.sources = Array.isArray(overview.sources) ? overview.sources : []
    renderSources()
    const current = selectedSource()
    if (state.selected && !current) {
      closeDetail()
    } else if (current) {
      syncDetailHeader(current)
      if (isHistoryDue()) {
        await refreshSelectedSeries()
      } else {
        renderExtra(current)
      }
    }
    setStatus(`Updated ${formatClock(Date.now(), true)}`)
  } catch (error) {
    setStatus('Refresh failed; retrying every second.', true)
    console.error(error)
  }
}

// The one-second heartbeat: refreshes everything, unless the last beat's answers are not all there yet.
async function refreshAll() {
  if (!state.refreshing) {
    state.refreshing = true
    await refreshOverviewAndSeries().finally(() => {
      state.refreshing = false
    })
  }
}

// Asks whether a source is to go; only its own button says yes, not the other one and not Escape.
function isRemovalWanted(name) {
  const { removeDialog, removeQuestion } = elements
  removeQuestion.textContent = `Remove "${name}" from the monitor and delete its stored history?`
  removeDialog.returnValue = ''
  removeDialog.showModal()
  return new Promise((resolvePromise) => {
    removeDialog.addEventListener('close', () => resolvePromise(removeDialog.returnValue === 'remove'), { once: true })
  })
}

// Removes the open source after confirmation and drops it from the page immediately.
async function removeSelectedSource() {
  const {selected} = state
  if (!selected || !(await isRemovalWanted(selected.name))) {
    return
  }
  elements.removeSource.disabled = true
  try {
    const response = await fetch(`/api/source/${encodeURIComponent(selected.name)}`, { method: 'DELETE' })
    if (response.status === 401) {
      window.location.assign('/login')
      return
    }
    if (response.status !== 204 && response.status !== 404) {
      throw new Error(`request failed with status ${response.status}`)
    }
    state.removals += 1
    state.sources = state.sources.filter((source) => source.name !== selected.name || source.kind !== selected.kind)
    if (state.selected === selected) {
      closeDetail() // else another source was opened meanwhile, and stays open
    }
    renderSources()
    setStatus('Source removed.', false)
  } catch (error) {
    elements.removeSource.disabled = false
    setStatus('Could not remove the source.', true)
    console.error(error)
  }
}

// Wires the static buttons and starts the one-second refresh loop.
function startPage() {
  elements.rangeControls.addEventListener('click', (event) => {
    const button = event.target instanceof Element ? event.target.closest('[data-minutes]') : null
    if (!button) {
      return
    }
    const minutes = Number(button.dataset.minutes)
    if (!Object.hasOwn(HISTORY_RANGE_LABELS, minutes)) {
      return
    }
    state.minutes = minutes
    state.seriesLoadedAt = null
    updateRangeButtons()
    updateDetailSummary()
    if (state.selected) {
      void loadSelectedSeriesSafely()
    }
  })
  elements.removeSource.addEventListener('click', () => void removeSelectedSource())
  void refreshAll()
  setInterval(() => void refreshAll(), REFRESH_INTERVAL_MS)
}

startPage()
