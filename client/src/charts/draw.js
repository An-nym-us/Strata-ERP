// What Chart.js is told to draw for a chart's numbers (chart.js), in the colours of style.css.
// Only the parts of the library that are used are taken into the client.
import { ArcElement, BarController, BarElement, CategoryScale, Chart, DoughnutController, Filler, LineController, LineElement, LinearScale, PointElement, Tooltip } from 'chart.js'

import { session } from '../server/api.js'
import { changeOf, showChange } from './compared.js'
import { digitsOfMeasure, showMeasure } from './measures.js'
import { formatNumber } from '../server/moments.js'
import { device } from '../shared/device.js'
import { reducedMotion } from '../shared/motion.js'
import { t } from '../shared/texts.js'

Chart.register(ArcElement, BarController, BarElement, CategoryScale, DoughnutController, Filler, LinearScale, LineController, LineElement, PointElement, Tooltip)

const LONGEST = 22 // letters of a name under a bar
const ALL_NAMED = 12 // so many bars at the most are each named, slanted where there is little room; of more, some are
const CROWDED = 60 // points on a line before they lose their dots

const ink = (name) => getComputedStyle(document.documentElement).getPropertyValue(name).trim()
const paint = (slot) => ink(slot < 0 ? '--series-rest' : `--series-${slot + 1}`)
const short = (value) => new Intl.NumberFormat(session.lang || 'en', { notation: 'compact', maximumFractionDigits: 1 }).format(value)
const cut = (name, longest = LONGEST) => (name.length > longest ? `${name.slice(0, longest - 1)}…` : name)

// On a phone bars lie down, each under its whole name: there is no width for names beside each other. How thick the bars of
// one name are together, how high its row is with the name, and so how high the whole drawing is; null where bars stand.
const NAME_ROOM = 34
const LONGEST_LYING = 44
export function lyingBars({ chart, xs, parts }) {
  if (!device.phone || chart.kind !== 'bar') {
    return null
  }
  const beside = chart.by && !chart.stacked ? parts.length : 1
  const thick = beside > 1 ? 12 : 18
  const together = beside * thick
  return { thick, together, high: (xs.length * (together + NAME_ROOM)) + 60 }
}

function pieSet(parts, off) {
  return [{ data: parts.map((one) => (off.includes(one.key) ? 0 : one.total)), backgroundColor: parts.map((one) => paint(one.slot)), borderColor: ink('--paper'), borderWidth: 2, hoverOffset: 8 }]
}

function lineSet(one, piled, alone) {
  const colour = paint(one.slot)
  return {
    borderColor: colour,
    backgroundColor: colour + (piled ? '55' : '1f'),
    fill: piled ? 'stack' : alone && 'origin',
    borderWidth: 2,
    pointRadius: one.values.length > CROWDED ? 0 : 4,
    pointHoverRadius: 6,
    pointBackgroundColor: colour,
    pointBorderColor: ink('--paper'),
    pointBorderWidth: 2,
  }
}

function barSet(one, piled, beside, lying) {
  const colour = paint(one.slot)
  return {
    backgroundColor: colour,
    hoverBackgroundColor: `${colour}cc`,
    borderColor: ink('--paper'),
    borderWidth: piled ? { [lying ? 'right' : 'top']: 2 } : 0, // the gap between the parts of one bar
    borderRadius: 4,
    borderSkipped: 'start',
    ...(lying ? { barThickness: lying.thick } : { maxBarThickness: beside ? 24 : 44 }),
    categoryPercentage: 0.8,
    barPercentage: 0.9,
  }
}

function tooltip({ xs, parts, total, chart }) {
  const { by, measure, kind, compared } = chart
  const pie = kind === 'pie'
  const show = (value) => showMeasure(measure, value)
  return {
    backgroundColor: ink('--tip'),
    titleColor: ink('--ink'),
    bodyColor: ink('--ink'),
    footerColor: ink('--ink-soft'),
    borderColor: ink('--line-strong'),
    borderWidth: 1,
    padding: 10,
    boxPadding: 4,
    usePointStyle: true,
    filter: (item) => pie || !by || compared || item.raw !== 0,
    callbacks: {
      title: (items) => (items.length ? (pie ? parts : xs)[items[0].dataIndex].label : ''),
      label: (item) => {
        const whole = pie ? total : xs[item.dataIndex].total
        const share = (pie || by) && !compared && whole ? ` (${formatNumber((100 * item.raw) / whole, 1)}%)` : ''
        return `${pie || !by ? measure.label : item.dataset.label}: ${show(item.raw)}${share}`
      },
      footer: (items) => {
        if (!by || pie || items.length < 2) {
          return ''
        }
        return compared ? showChange(changeOf(items[0].raw, items[1].raw)) : `${t('Total')}: ${show(items.reduce((sum, item) => sum + item.raw, 0))}`
      },
    },
  }
}

function scales(shown) {
  const { xs, chart } = shown
  const lying = lyingBars(shown)
  const { by, stacked, measure } = chart
  const piled = Boolean(by) && stacked
  const soft = ink('--ink-soft')
  const nameOf = (at) => cut(xs[at] ? xs[at].label : '', lying ? LONGEST_LYING : LONGEST)
  const names = { stacked: piled, grid: { display: false }, border: { color: ink('--line-strong') }, ticks: { color: soft, maxRotation: 40, autoSkip: xs.length > ALL_NAMED, autoSkipPadding: 14, callback: nameOf } }
  const numbers = { stacked: piled, beginAtZero: true, grid: { color: ink('--line-soft'), drawTicks: false }, border: { display: false }, ticks: { color: soft, padding: 8, maxTicksLimit: 7, precision: digitsOfMeasure(measure) ? undefined : 0, callback: short } }
  if (!lying) {
    return { x: names, y: numbers }
  }
  // A name starts where its bar does and stands over it.
  Object.assign(names.ticks, { color: ink('--ink'), mirror: true, padding: 0, autoSkip: false, font: { size: 13 }, labelOffset: -((lying.together / 2) + 11) })
  names.border = { display: false }
  numbers.ticks.maxTicksLimit = 5
  return { x: numbers, y: names }
}

// `shown`: { chart, xs, parts (series or slices with their slot), total, off: keys not drawn };
// `press(x, series)` is called for a part that is pressed, when pressing does anything.
export function configOf(shown, hit, press) {
  const { chart, xs, parts, off } = shown
  const pie = chart.kind === 'pie'
  const piled = Boolean(chart.by) && chart.stacked
  const lying = lyingBars(shown)
  const look = (one) => (chart.kind === 'line' ? lineSet(one, piled, !chart.by) : barSet(one, piled, chart.by && !piled, lying))
  return {
    type: pie ? 'doughnut' : chart.kind,
    data: {
      labels: (pie ? parts : xs).map((one) => one.label),
      datasets: pie ? pieSet(parts, off) : parts.map((one) => ({ label: one.label, data: one.values, hidden: off.includes(one.key), ...look(one) })),
    },
    options: {
      responsive: true,
      maintainAspectRatio: false,
      indexAxis: lying ? 'y' : 'x',
      cutout: '58%',
      animation: reducedMotion() ? false : { duration: 550, easing: 'easeOutCubic' },
      interaction: pie ? { mode: 'nearest', intersect: true } : { mode: 'index', axis: lying ? 'y' : 'x', intersect: false },
      layout: { padding: lying ? 0 : 12 },
      scales: pie ? {} : scales(shown),
      plugins: { tooltip: tooltip(shown) },
      onHover: (event) => (event.native.target.style.cursor = press && hit(event).length ? 'pointer' : 'default'),
      onClick: (event) => {
        const [found] = press ? hit(event) : []
        return found ? press(found.index, found.datasetIndex) : undefined
      },
    },
  }
}

// One place a chart is drawn in: `draw` shows numbers, moving from the ones before where the
// chart is still the same one, and `clear` takes it away.
export function drawing(press) {
  let painted = null
  let drawnAs = ''
  let line = false
  // The part under the pointer. A line is thin, so of one the nearest point.
  const hit = (event) => painted.getElementsAtEventForMode(event.native, 'nearest', { intersect: !line, axis: 'xy' }, true)
  const clear = () => {
    if (painted) {
      painted.destroy()
      painted = null
    }
  }
  const draw = (canvas, shown) => {
    const next = configOf(shown, hit, press)
    const { kind, x, by } = shown.chart
    const as = [kind, x && x.text, by && by.text, Boolean(lyingBars(shown))].join()
    line = kind === 'line'
    if (painted && as === drawnAs && painted.canvas === canvas) {
      painted.data.labels = next.data.labels
      painted.data.datasets = next.data.datasets.map((set, at) => Object.assign(painted.data.datasets[at] || {}, set))
      painted.options = next.options
      painted.update()
      return
    }
    clear()
    painted = new Chart(canvas, next)
    drawnAs = as
  }
  return { draw, clear }
}
