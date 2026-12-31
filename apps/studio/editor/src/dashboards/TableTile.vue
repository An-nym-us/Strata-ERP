<script>
// Numbers by two things: a line for each of the one, a column for each of the other, and what they come to at the end of both. A press on
// a number, on what a line or a column is called or on a total opens the records behind it.
import { computed, ref, watch } from 'vue'

import { and } from '@client/shared/domain.js'
import { t } from '@client/shared/texts.js'
import { isAddedUp, waysToShow } from './measured.js'
import { MOST_ACROSS, MOST_LINES, hasPivot } from './table.js'

export default {
  name: 'TableTile',
  props: { tile: Object, said: Object, menus: Array, canOpen: Boolean },
  // open: { within: the conditions of the part, words: what it is called }, or { whole: true } for the ERP's own pivot table of all of it
  emits: ['open'],

  setup(props, { emit, expose }) {
    expose({})
    const shows = computed(() => props.said.measures.map((measure) => waysToShow(props.tile, measure).show))
    const isSplit = computed(() => props.said.measures.length > 1) // a number for each value in every column
    const heads = computed(() => (props.said.across && isSplit.value ? 2 : 1))
    const words = computed(() => {
      const [counted, by] = [props.said.measures.map((measure) => measure.label).join(', '), props.said.by.label]
      return props.said.across ? t('{0} for each {1} and each {2}', counted, by, props.said.across.label) : t('{0} for each {1}', counted, by)
    })
    // The cells of a line, one for each number: { key, text, isNone, isTotal, parts: what it stands for besides the line, [{ label, within }] }.
    const cellsOf = (cells, all) => [...cells.map((numbers, at) => ({ numbers, parts: [props.said.columns[at]], isTotal: false })), { numbers: all, parts: [], isTotal: Boolean(props.said.across) }]
      .flatMap(({ numbers, parts, isTotal }, at) => numbers.map((value, nth) => ({ key: `${at} ${nth}`, text: value === null ? '–' : shows.value[nth](value), isNone: value === null, isTotal, parts })))
    const lines = computed(() => props.said.lines.map((line) => ({ ...line, shown: cellsOf(line.cells, line.all) })))
    const totals = computed(() => (props.said.lines.length > 1 ? cellsOf(props.said.columns.map((column) => column.all), props.said.all) : null))
    const openPart = (...parts) => emit('open', { within: and(...parts.map((part) => part.within)), words: parts.map((part) => part.label).join(' / ') })
    const notes = computed(() => {
      const { lines: down, columns } = props.said.cut
      return [
        down && (down === 'dates' ? t('Only the latest {0} are shown.', MOST_LINES) : t('Only the {0} largest are shown. The totals count all of them.', MOST_LINES)),
        columns && (columns === 'dates' ? t('Only the latest {0} columns are shown.', MOST_ACROSS) : t('Only the {0} largest columns are shown. The totals count all of them.', MOST_ACROSS)),
      ].filter(Boolean)
    })
    // The pivot table adds up: one of averages would say something else than the tile.
    const isKnownThere = ref(false)
    watch([() => props.menus, () => props.tile.model, () => props.canOpen], async ([menus, model, canOpen]) => {
      isKnownThere.value = false
      const found = canOpen && await hasPivot(menus, model).catch(() => false) // one that cannot be asked is not offered
      if (model === props.tile.model && canOpen === props.canOpen) {
        isKnownThere.value = found
      }
    }, { immediate: true })
    const canOpenWhole = computed(() => isKnownThere.value && props.said.values.every(isAddedUp))
    return { isSplit, heads, words, lines, totals, openPart, notes, canOpenWhole, t }
  },
}
</script>

<template>
  <p v-if="!lines.length" class="ds-nothing">{{ t('Nothing here right now') }}</p>
  <template v-else>
    <div class="ds-table" tabindex="0" role="region" :aria-label="tile.title || words">
      <table>
        <caption class="sr">{{ words }}</caption>
        <template v-if="heads === 2"><colgroup /><colgroup v-for="at in said.columns.length + 1" :key="at" :span="said.measures.length" /></template>
        <thead>
          <tr>
            <th scope="col" class="ds-first" :rowspan="heads">{{ said.by.label }}</th>
            <template v-if="said.across">
              <th v-for="column in said.columns" :key="column.key" class="number" :scope="isSplit ? 'colgroup' : 'col'" :colspan="said.measures.length"><button v-if="canOpen" type="button" @click="openPart(column)">{{ column.label }}</button><template v-else>{{ column.label }}</template></th>
              <th class="ds-all number" :scope="isSplit ? 'colgroup' : 'col'" :colspan="said.measures.length">{{ t('All') }}</th>
            </template>
            <template v-else><th v-for="measure in said.measures" :key="measure.name" class="number" scope="col">{{ measure.label }}</th></template>
          </tr>
          <tr v-if="heads === 2"><template v-for="at in said.columns.length + 1" :key="at"><th v-for="measure in said.measures" :key="measure.name" class="number" :class="{'ds-all': at > said.columns.length}" scope="col">{{ measure.label }}</th></template></tr>
        </thead>
        <tbody>
          <tr v-for="line in lines" :key="line.key">
            <th scope="row" class="ds-first"><button v-if="canOpen" type="button" @click="openPart(line)">{{ line.label }}</button><template v-else>{{ line.label }}</template></th>
            <td v-for="cell in line.shown" :key="cell.key" class="number" :class="{'ds-all': cell.isTotal}"><button v-if="canOpen && !cell.isNone" type="button" @click="openPart(line, ...cell.parts)">{{ cell.text }}</button><template v-else>{{ cell.text }}</template></td>
          </tr>
        </tbody>
        <tfoot v-if="totals">
          <tr>
            <th scope="row" class="ds-first">{{ t('All') }}</th>
            <td v-for="cell in totals" :key="cell.key" class="number" :class="{'ds-all': cell.isTotal}"><button v-if="canOpen && !cell.isNone" type="button" @click="openPart(...cell.parts)">{{ cell.text }}</button><template v-else>{{ cell.text }}</template></td>
          </tr>
        </tfoot>
      </table>
    </div>
    <small v-for="note in notes" :key="note" class="ds-cut">{{ note }}</small>
    <button v-if="canOpenWhole" type="button" class="ds-more" @click="$emit('open', {whole: true})">{{ t('Open the whole table') }}</button>
  </template>
</template>
