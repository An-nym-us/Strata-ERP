<script>
// The records as a chart, drawn from the model's graph view: bars, a line or a pie of a number or
// of how many there are, by one field and then by another. A press on a part opens the records
// behind it. How it is drawn is kept in the address, so that back finds the same chart.
import { computed, nextTick, onBeforeUnmount, onMounted, reactive, ref, watch } from 'vue'

import { session } from '../server/api.js'
import { useDebugScreen } from '../debug/debug-screen.js'
import { chartFrom, chartText, coloursOf, readChart, slicesOf } from './chart.js'
import { changeOf, drawnCompared, readComparedChart, showChange } from './compared.js'
import { and } from '../shared/domain.js'
import { drawing, lyingBars } from './draw.js'
import { device } from '../shared/device.js'
import { formatNumber } from '../server/moments.js'
import { t } from '../shared/texts.js'
import { useTotals } from './totals.js'
import { givenForLife } from '../shared/for-life.js'
import ControlPanel from '../search/ControlPanel.vue'
import FieldMenu from './FieldMenu.vue'
import RecordCount from '../search/RecordCount.vue'
import TotalCell from './TotalCell.vue'

const KINDS = {
  bar: 'M2 9h3v5H2zM6.5 5h3v9h-3zM11 2h3v12h-3z',
  line: 'M1.5 12.5 6 7l3.2 2.8 5-6.3 1.1.9-6.1 7.6L6.1 9.2l-3.4 4.3z',
  pie: 'M7 2v7h7a6.5 6.5 0 1 1-7-7zm2-1a6.5 6.5 0 0 1 6 6H9z',
}
const ORDERS = { desc: 'M1 3h3v11H1zM6 7h3v7H6zM11 10h3v4h-3z', asc: 'M1 10h3v4H1zM6 7h3v7H6zM11 3h3v11h-3z' }

export default {
  name: 'GraphView',
  components: { ControlPanel, FieldMenu, RecordCount, TotalCell },
  props: { action: Object, screens: Object, trail: Object, kind: String, crumbs: Array },

  setup(props, { expose }) {
    expose({})
    const { action, screens, kind: drawnAs } = givenForLife(props, 'action', 'screens', 'kind')
    const { search, fields, parts, measures, dimensions, groupings, data, load, linked, follow } = useTotals(props, screens.graph)
    const { comparing } = search
    const chart = computed(() => chartFrom(search.view.chart, parts, fields, measures, groupings()))
    follow((ask, domain, compared) => {
      const wanted = chart.value
      return compared ? readComparedChart(ask, compared, wanted).then((read) => ({ ...read, chart: drawnCompared(wanted) })) : readChart(ask, domain, wanted).then((read) => ({ ...read, chart: wanted }))
    })
    useDebugScreen({
      model: action.res_model,
      viewType: drawnAs || 'graph',
      viewId: screens.ids?.[drawnAs || 'graph'] || 0,
      actionId: Number(action.id) || 0,
      fields,
    })
    const canvas = ref(null)
    const look = reactive({ table: false, off: [] }) // the numbers in place of the chart; the parts put out by a press on the legend

    // Another way to draw it: kept in the address as a step of its own.
    const keep = (text) => {
      search.view.chart = text
      search.keep()
      load()
    }
    const measured = computed(() => [chart.value.measure.name])
    const change = (part) => keep(chartText({ ...chart.value, ...part }))
    const measureBy = (name) => change({ measure: measures.find((one) => one.name === name) })
    const groupedBy = (text, which) => {
      const said = chartText(chart.value).split(',')
      said[which] = text
      search.view.group = '' // what the search panel grouped by gives way to what is chosen here
      keep(said.join(','))
    }
    const orderBy = (order) => change({ order: chart.value.order === order ? '' : order })

    // What is drawn: the series of a chart or the slices of a pie, each with its colour.
    const shown = computed(() => {
      const { read } = data
      if (!read) {
        return null
      }
      const { x, by, kind } = read.chart
      const pie = kind === 'pie'
      const ones = pie ? slicesOf(read.xs) : read.series
      const field = pie ? x : by
      const slots = field ? coloursOf(`${action.res_model}/${field.name}`, ones.map((one) => one.key)) : [0]
      return { chart: read.chart, pie, xs: read.xs, parts: ones.map((one, at) => ({ ...one, slot: slots[at] })), total: pie ? ones.reduce((sum, one) => sum + one.total, 0) : 0, off: look.off }
    })
    const lying = computed(() => shown.value && lyingBars(shown.value))
    const isEmpty = computed(() => Boolean(data.read) && !data.read.series.some((one) => one.values.some((value) => value)))

    // A press on a bar, a point or a slice: the records it stands for.
    function openPart(at, seriesAt) {
      const { pie, xs, parts: ones } = shown.value
      if (ones[seriesAt] && ones[seriesAt].then) {
        return xs[at].before && search.openWithin(xs[at].before, [xs[at].label, ones[seriesAt].label].filter((one, place) => place || xs[at].before.length).join(' / '), true)
      }
      const named = (pie ? [ones[at]] : [xs[at], ones[seriesAt]]).filter((one) => one && one.domain.length)
      return search.openWithin(and(...named.map((one) => one.domain)), named.map((one) => one.label).join(' / '))
    }
    const toggle = (key) => (look.off = look.off.includes(key) ? look.off.filter((one) => one !== key) : [...look.off, key])

    const picture = drawing(linked && openPart)
    watch(
      () => [data.read, look.table, look.off, session.theme, device.phone, chart.value.measure.currency],
      async ([read], [before] = []) => {
        if (read !== before && look.off.length) {
          look.off = []
        }
        await nextTick()
        if (canvas.value && !isEmpty.value) {
          picture.draw(canvas.value, shown.value)
        } else {
          picture.clear()
        }
      },
    )
    onMounted(load)
    onBeforeUnmount(picture.clear)

    const notice = computed(() => {
      const said = data.read && data.read.cut
      return said === 'dates' ? t('Only the latest {0} are shown.', formatNumber(data.read.xs.length)) : said ? t('Only the largest are shown.') : ''
    })
    const legend = computed(() => (shown.value && (shown.value.pie || shown.value.parts.length > 1) ? shown.value.parts : []))
    const kindNames = { bar: t('Bars'), line: t('Line'), pie: t('Pie') }
    const orderNames = { desc: t('Largest first'), asc: t('Smallest first') }
    const colourOf = (one) => `var(--series-${one.slot < 0 ? 'rest' : one.slot + 1})`
    return { canvas, data, look, chart, measured, measureBy, measures, dimensions, shown, lying, legend, isEmpty, notice, changeOf, showChange, change, groupedBy, orderBy, openPart, toggle, colourOf, KINDS, ORDERS, kindNames, orderNames, linked, comparing, t }
  },
}
</script>

<template>
  <div class="chart-page">
    <ControlPanel :crumbs="crumbs"><template #right><span class="pager"><span class="pager-text"><RecordCount :count="data.count" :action="action" /></span></span></template></ControlPanel>
    <div class="chart-bar">
      <FieldMenu :options="measures" :chosen="measured" @pick="measureBy"><span class="muted">{{ t('Measure') }}</span> {{ chart.measure.label }} ▾</FieldMenu>
      <FieldMenu :options="dimensions" :chosen="chart.x ? [chart.x.text] : []" :none="t('None')" @pick="(text) => groupedBy(text, 2)"><span class="muted">{{ t('By') }}</span> {{ chart.x ? chart.x.label : t('None') }} ▾</FieldMenu>
      <FieldMenu v-if="chart.x && chart.kind !== 'pie' && !comparing" :options="dimensions.filter((one) => one.name !== chart.x.name)" :chosen="chart.by ? [chart.by.text] : []" :none="t('None')" @pick="(text) => groupedBy(text, 3)"><span class="muted">{{ t('Then by') }}</span> {{ chart.by ? chart.by.label : t('None') }} ▾</FieldMenu>
      <span class="chart-tools">
        <button v-if="chart.by && chart.kind !== 'pie' && !comparing" class="btn" :class="{on: chart.stacked}" type="button" :aria-pressed="chart.stacked" @click="change({stacked: !chart.stacked})">{{ t('Stacked') }}</button>
        <span v-if="chart.kind !== 'pie'" class="kinds" role="group">
          <button v-for="(shape, order) in ORDERS" :key="order" class="kind" :class="{on: chart.order === order}" type="button" :title="orderNames[order]" :aria-label="orderNames[order]" :aria-pressed="chart.order === order" @click="orderBy(order)"><svg viewBox="0 0 16 16" width="16" height="16" aria-hidden="true"><path :d="shape" fill="currentColor" /></svg></button>
        </span>
        <span class="kinds" role="group">
          <button v-for="(shape, one) in KINDS" :key="one" class="kind" :class="{on: chart.kind === one}" type="button" :title="kindNames[one]" :aria-label="kindNames[one]" :aria-pressed="chart.kind === one" @click="change({kind: one})"><svg viewBox="0 0 16 16" width="16" height="16" aria-hidden="true"><path :d="shape" fill="currentColor" /></svg></button>
        </span>
        <button class="btn" :class="{on: look.table}" type="button" :aria-pressed="look.table" @click="look.table = !look.table">{{ t('Numbers') }}</button>
      </span>
    </div>
    <div v-if="!shown" class="empty">{{ t('Cooking...') }}</div>
    <div v-else class="chart-sheet">
      <div v-if="isEmpty" class="empty">{{ t('No records match.') }}</div>
      <div v-else-if="look.table" class="pivot-scroll">
        <table class="pivot">
          <thead><tr><th class="pivot-name">{{ chart.x ? chart.x.label : '' }}</th><th v-for="one in data.read.series" :key="one.key" class="num">{{ one.label }}</th><th v-if="data.read.series.length > 1" class="num">{{ shown.chart.compared ? t('Change') : t('Total') }}</th></tr></thead>
          <tbody>
            <tr v-for="(one, at) in data.read.xs" :key="one.key">
              <th class="pivot-name">{{ one.label }}</th>
              <td v-for="(series, index) in data.read.series" :key="series.key" class="num"><TotalCell :measure="chart.measure" :value="series.values[at]" :opens="linked && !shown.pie && series.values[at] !== 0" @open="openPart(at, index)" /></td>
              <td v-if="shown.chart.compared" class="num whole">{{ showChange(changeOf(data.read.series[0].values[at], data.read.series[1].values[at])) }}</td>
              <td v-else-if="data.read.series.length > 1" class="num whole"><TotalCell :measure="chart.measure" :value="one.total" /></td>
            </tr>
          </tbody>
        </table>
      </div>
      <div v-else class="chart-draw" :class="{pie: shown.pie}">
        <div class="chart-canvas" :class="{lying}" :style="lying ? {height: `${lying.high}px`} : null">
          <canvas ref="canvas" role="img" :aria-label="chart.measure.label + (chart.x ? ` / ${chart.x.label}` : '')" />
          <div v-if="shown.pie" class="pie-total"><strong><TotalCell :measure="chart.measure" :value="shown.total" /></strong><span class="muted">{{ chart.measure.label }}</span></div>
        </div>
        <ul v-if="legend.length" class="legend">
          <li v-for="one in legend" :key="one.key"><button type="button" :class="{off: look.off.includes(one.key)}" :aria-pressed="!look.off.includes(one.key)" @click="toggle(one.key)"><i :style="{background: colourOf(one)}" /><span class="legend-name">{{ one.label }}</span><span v-if="shown.pie" class="muted num"><TotalCell :measure="chart.measure" :value="one.total" /></span></button></li>
        </ul>
      </div>
      <p v-if="notice" class="chart-note muted">{{ notice }}</p>
    </div>
  </div>
</template>
