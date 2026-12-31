<script>
// The part of the panel for a table: what it has a line and a column for, what it counts and how its lines stand.
import { computed } from 'vue'

import { COUNT, partName } from '@client/charts/measures.js'
import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import { HOWS, MOST_VALUES, withChosen } from './choices.js'

const ORDERS = [['', t('The largest first')], ['asc', t('The smallest first')], ['name', t('By name')]]

export default {
  name: 'EditTable',
  components: { PanelPart, PanelPick, StudioIcon },
  props: { tile: Object, fits: Object },

  setup(props, { expose }) {
    expose({})
    const board = useSide()
    const partsOf = (name) => props.fits.partsOf(name).map((part) => [part, partName(part)])
    const isDate = (name) => partsOf(name).length > 0
    const parts = computed(() => partsOf(props.tile.by))
    const acrossParts = computed(() => partsOf(props.tile.across || ''))
    const withNow = (choices, name) => withChosen(choices, name, props.fits.byName[name]?.label)
    const forLines = computed(() => withNow(props.fits.groups, props.tile.by))
    const forColumns = computed(() => [['', t('Nothing, one column alone')], ...withNow(props.fits.groups.filter(([name]) => name !== props.tile.by), props.tile.across)])
    // Dates stand one after the other, so for them no order is offered and none is kept; and nothing stands along both sides.
    const setBy = (by) => board.say({ by, part: isDate(by) ? 'month' : '', order: isDate(by) ? '' : props.tile.order, ...(props.tile.across === by ? { across: '', across_part: '' } : {}) })
    const setAcross = (across) => board.say({ across, across_part: isDate(across) ? 'month' : '' })
    const acrossPart = computed(() => props.tile.across_part || 'month')
    const setAcrossPart = (part) => board.say({ across_part: part })

    const all = computed(() => [[COUNT, t('How many there are')], ...props.fits.measures])
    const labelOf = (value) => all.value.find(([name]) => name === value)?.[1] || value
    const free = computed(() => (props.tile.values.length < MOST_VALUES ? all.value.filter(([name]) => !props.tile.values.includes(name)) : []))
    const isMeasured = (values) => values.some((value) => value !== COUNT)
    const setValues = (values) => board.say({ values, how: isMeasured(values) ? props.tile.how : '' })
    const takeOff = (value) => setValues(props.tile.values.filter((one) => one !== value))
    const add = (value) => value && setValues([...props.tile.values, value])
    return { board, parts, acrossParts, acrossPart, forLines, forColumns, setBy, setAcross, setAcrossPart, labelOf, free, isMeasured, takeOff, add, HOWS, ORDERS, t }
  },
}
</script>

<template>
  <PanelPick :label="t('A line for each')" listed :model-value="tile.by" :choices="forLines" @update:model-value="setBy" />
  <PanelPick v-if="parts.length" :label="t('One for each')" listed :model-value="tile.part || 'month'" :choices="parts" @update:model-value="board.say({part: $event})" />
  <PanelPick :label="t('A column for each')" listed :model-value="tile.across || ''" :choices="forColumns" @update:model-value="setAcross" />
  <PanelPick v-if="acrossParts.length" :label="t('One for each')" listed :model-value="acrossPart" :choices="acrossParts" @update:model-value="setAcrossPart" />
  <PanelPart :title="t('What is counted')">
    <div v-for="value in tile.values" :key="value" class="st-taken"><b>{{ labelOf(value) }}</b><button v-if="tile.values.length > 1" type="button" class="quiet st-button" :title="t('Take it off')" :aria-label="t('Take it off')" @click="takeOff(value)"><StudioIcon name="x" :size="13" /></button></div>
    <select v-if="free.length" class="st-more" :aria-label="t('Add a number')" @change="add($event.target.value), $event.target.value = ''"><option value="">{{ t('Add a number...') }}</option><option v-for="[name, label] in free" :key="name" :value="name">{{ label }}</option></select>
  </PanelPart>
  <PanelPick v-if="isMeasured(tile.values)" :label="t('Of all of them')" listed :model-value="tile.how === 'sum' ? '' : tile.how || ''" :choices="HOWS" @update:model-value="board.say({how: $event})" />
  <PanelPick v-if="!parts.length" :label="t('Order')" listed :model-value="tile.order || ''" :choices="ORDERS" @update:model-value="board.say({order: $event})" />
</template>
