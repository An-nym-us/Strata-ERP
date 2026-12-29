<script>
// The records as a table of totals, drawn from the model's pivot view: groups down the side and
// across the top, opened one level at a time, with a total of each number where they cross. A
// press on a number opens the records behind it. What the table is made of is kept in the address;
// what is opened and how it is sorted is found again when one comes back.
import { computed, onBeforeUnmount, onMounted, reactive } from 'vue'

import { api, session } from '../server/api.js'
import { useDebugScreen } from '../debug/debug-screen.js'
import { changeOf, readComparedPivot, showChange } from './compared.js'
import { and } from '../shared/domain.js'
import { pivotRows, saveFile } from '../shared/exchange.js'
import { keepBoard, keptBoard } from '../boards/kanban.js'
import { dimensionFrom } from './measures.js'
import { staggerOf } from '../shared/motion.js'
import { cellKey, columnsOf, pivotFrom, pivotText, readPivot, rowsOf, shadesOf } from './pivot.js'
import { attempt } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { useTotals } from './totals.js'
import { givenForLife } from '../shared/for-life.js'
import ControlPanel from '../search/ControlPanel.vue'
import FieldMenu from './FieldMenu.vue'
import PivotOpen from './PivotOpen.vue'
import RecordCount from '../search/RecordCount.vue'
import TotalCell from './TotalCell.vue'

export default {
  name: 'PivotView',
  components: { ControlPanel, FieldMenu, PivotOpen, RecordCount, TotalCell },
  props: { action: Object, screens: Object, trail: Object, kind: String, crumbs: Array },

  setup(props, { expose }) {
    expose({})
    const { action, screens, kind } = givenForLife(props, 'action', 'screens', 'kind')
    const { search, fields, parts, measures, dimensions, groupings, data, load, linked, follow } = useTotals(props, screens.pivot)
    const pivot = computed(() => pivotFrom(search.view.table, parts, fields, measures, groupings()))
    let opened = new Map() // what the person opened (true) and closed (false), by the group's key
    follow((ask, domain, compared) => {
      const wanted = pivot.value
      return (compared ? readComparedPivot(ask, compared, wanted, opened) : readPivot(ask, domain, wanted, opened)).then((read) => ({ ...read, pivot: wanted }))
    })
    useDebugScreen({
      model: action.res_model,
      viewType: kind || 'pivot',
      viewId: screens.ids?.[kind || 'pivot'] || 0,
      actionId: Number(action.id) || 0,
      fields,
    })
    const look = reactive({ sort: null, shaded: true })
    const place = () => `pivot/${action.id}/${action.active}/${pivotText(pivot.value)}`

    function change(part) {
      look.sort = null // the columns or measures may be other ones now: a key that is gone would sort by nothing
      search.view.table = pivotText({ ...pivot.value, ...part })
      search.view.group = '' // what the search panel grouped by is a row of the table now
      search.keep()
      return load()
    }
    const add = (side, text) => change({ [side]: [...pivot.value[side], dimensionFrom(text, fields)] })
    const drop = (side, at) => {
      opened = new Map()
      return change({ [side]: pivot.value[side].filter((_, index) => index !== at) })
    }
    const swap = () => change({ rows: pivot.value.cols, cols: pivot.value.rows })
    const tick = (name) => {
      const has = pivot.value.measures.some((one) => one.name === name)
      const next = has ? pivot.value.measures.filter((one) => one.name !== name) : [...pivot.value.measures, measures.find((one) => one.name === name)]
      return next.length ? change({ measures: next }) : undefined
    }
    const free = computed(() => dimensions.filter((one) => ![...pivot.value.rows, ...pivot.value.cols].some((used) => used.name === one.name)))

    const toggle = (node) => {
      opened.set(node.key, !node.open)
      return load()
    }
    // Under the last level there is nothing yet: a field to go on by is chosen there. Only that
    // group opens; the others of its level stay closed.
    function goOn(side, node, text) {
      const level = (one) => (one.depth === node.depth ? [one] : one.children.flatMap(level))
      level(side === 'rows' ? data.read.row : data.read.column).forEach((one) => opened.set(one.key, one.key === node.key))
      return add(side, text)
    }
    const isLast = (side, node) => node.depth >= data.read.pivot[side].length

    const rows = computed(() => (data.read ? rowsOf(data.read.row, data.read.cells, look.sort) : []))
    const heads = computed(() => (data.read ? columnsOf(data.read.column) : { columns: [], lines: [], depth: 0 }))
    // The numbers under each column: every measure once, or where two times are compared each of them and how it changed.
    // { name, label, measure, index: the measure's place, valueOf(row, column), then, change }.
    const shown = computed(() => {
      const { read } = data
      return (read ? read.pivot.measures : []).flatMap((measure, index) => {
        const valueIn = (cells) => (row, column) => (cells.get(cellKey(row, column)) || [])[index]
        const now = { name: measure.name, label: measure.label, measure, index, valueOf: valueIn(read.cells) }
        if (!read.before) {
          return [now]
        }
        const before = valueIn(read.before)
        return [
          { ...now, label: `${measure.label} · ${read.times[0]}` },
          { ...now, name: `${measure.name}/then`, label: read.times[1], valueOf: before, then: true },
          { ...now, name: `${measure.name}/change`, label: t('Change'), valueOf: (row, column) => changeOf(now.valueOf(row, column), before(row, column)), change: true },
        ]
      })
    })
    const shade = computed(() => (data.read && look.shaded ? shadesOf(rows.value, heads.value.columns, data.read.cells, data.read.pivot.measures) : () => 0))
    // The numbers of one row, left to right, as `shown` says for each column.
    const numbersOf = (row) =>
      heads.value.columns.flatMap((column) =>
        shown.value.map((one) => ({
          key: `${column.key}/${one.name}`,
          column,
          ...one,
          value: one.valueOf(row, column),
          whole: !column.depth && heads.value.depth > 0,
          shade: `${one.then || one.change ? 0 : Math.round(100 * shade.value(row, column, one.index))}%`,
        })),
      )
    const sortBy = (column, measure) => {
      const same = look.sort && look.sort.column === column.key && look.sort.measure === measure
      const turned = () => (look.sort.desc ? { ...look.sort, desc: false } : null)
      look.sort = same ? turned() : { column: column.key, measure, desc: true }
    }
    const sortMark = (column, measure) => (look.sort && look.sort.column === column.key && look.sort.measure === measure ? (look.sort.desc ? ' ▼' : ' ▲') : '')
    const openCell = (row, { column, then }) => search.openWithin(and(row.domain, column.domain), [...row.names, ...column.names, ...(then ? [data.read.times[1]] : [])].join(' / '), then)
    // The table as it stands, as an Excel file: offered to who may export.
    const download = () =>
      attempt(async () => {
        const valueOf = (row, column, index) => shown.value[index].valueOf(row, column) ?? null
        saveFile(await api.sheets('write', { name: action.name, format: 'xlsx', rows: pivotRows(rows.value, heads.value.columns, shown.value, valueOf) }))
      })
    onMounted(() => {
      const kept = keptBoard(place())
      if (kept) {
        opened = new Map(kept.opened)
        look.sort = kept.sort
      }
      load()
    })
    onBeforeUnmount(() => keepBoard(place(), { opened: [...opened], sort: look.sort }))
    const sides = [['rows', t('Rows')], ['cols', t('Columns')]]
    return { data, look, pivot, measures, free, rows, heads, shown, numbersOf, showChange, sortBy, sortMark, openCell, isLast, toggle, goOn, add, drop, swap, tick, linked, sides, staggerOf, download, session, t }
  },
}
</script>

<template>
  <div class="chart-page">
    <ControlPanel :crumbs="crumbs"><template #right><span class="pager"><span class="pager-text"><RecordCount :count="data.count" :action="action" /></span></span></template></ControlPanel>
    <div class="chart-bar">
      <FieldMenu :options="measures" :chosen="pivot.measures.map((one) => one.name)" several @pick="tick"><span class="muted">{{ t('Measures') }}</span> {{ pivot.measures.map((one) => one.label).join(', ') }} ▾</FieldMenu>
      <span v-for="[side, label] in sides" :key="side" class="pivot-side">
        <span class="muted">{{ label }}</span>
        <span v-for="(one, at) in pivot[side]" :key="one.text" class="facet group">{{ one.label }}<button class="tag-x" type="button" :aria-label="t('Remove')" @click="drop(side, at)">×</button></span>
        <FieldMenu v-if="free.length" :options="free" :title="t('Add')" quiet @pick="(text) => add(side, text)">+</FieldMenu>
      </span>
      <span class="chart-tools">
        <button class="btn" type="button" :disabled="!pivot.rows.length && !pivot.cols.length" :title="t('Rows become columns')" @click="swap">⇄ {{ t('Swap') }}</button>
        <button class="btn" :class="{on: look.shaded}" type="button" :aria-pressed="look.shaded" @click="look.shaded = !look.shaded">{{ t('Shades') }}</button>
        <button v-if="session.user.may_export" class="btn" type="button" :disabled="!data.count" @click="download">{{ t('Download') }}</button>
      </span>
    </div>
    <div v-if="!data.read" class="empty">{{ t('Cooking...') }}</div>
    <div v-else class="chart-sheet">
      <div v-if="!data.count && !data.read.before" class="empty">{{ t('No records match.') }}</div>
      <div v-else class="pivot-scroll">
        <table class="pivot">
          <thead>
            <tr>
              <th class="pivot-name" :rowspan="heads.depth + 2" />
              <th :colspan="heads.columns.length * shown.length" class="pivot-head"><PivotOpen :node="data.read.column" :last="isLast('cols', data.read.column)" :free="free" @unfold="toggle(data.read.column)" @pick="(text) => goOn('cols', data.read.column, text)" />{{ t('Total') }}</th>
            </tr>
            <tr v-for="(line, at) in heads.lines" :key="at">
              <th v-for="head in line" :key="head.node.key" :colspan="head.span * shown.length" :rowspan="head.down" class="pivot-head"><PivotOpen :node="head.node" :last="isLast('cols', head.node)" :free="free" @unfold="toggle(head.node)" @pick="(text) => goOn('cols', head.node, text)" />{{ head.node.label }}</th>
              <th v-if="at === 0" :colspan="shown.length" :rowspan="heads.depth" class="pivot-head whole">{{ t('Total') }}</th>
            </tr>
            <tr>
              <template v-for="column in heads.columns" :key="column.key"><th v-for="one in shown" :key="one.name" class="num" :class="{whole: !column.depth && heads.depth}"><template v-if="one.then || one.change">{{ one.label }}</template><button v-else class="cell-link" type="button" :title="t('Sort')" @click="sortBy(column, one.index)">{{ one.label }}{{ sortMark(column, one.index) }}</button></th></template>
            </tr>
          </thead>
          <transition-group tag="tbody" name="pivot-row">
            <tr v-for="(row, at) in rows" :key="row.key" :class="{whole: !row.depth}" :style="{'--i': staggerOf(at, 14, 20)}">
              <th class="pivot-name" :style="{'--deep': row.depth}"><PivotOpen :node="row" :last="isLast('rows', row)" :free="free" @unfold="toggle(row)" @pick="(text) => goOn('rows', row, text)" />{{ row.label }}</th>
              <td v-for="cell in numbersOf(row)" :key="cell.key" class="num" :class="{whole: cell.whole}" :style="{'--shade': cell.shade}"><span v-if="cell.change" :class="cell.value < 0 ? 'change-less' : 'change-more'">{{ showChange(cell.value) }}</span><TotalCell v-else :measure="cell.measure" :value="cell.value" :opens="linked" @open="openCell(row, cell)" /></td>
            </tr>
          </transition-group>
        </table>
      </div>
      <p v-if="data.read.cut" class="chart-note muted">{{ t('Only the first {0} rows and {1} columns of a level are shown.', data.read.most.rows, data.read.most.columns) }}</p>
    </div>
  </div>
</template>
