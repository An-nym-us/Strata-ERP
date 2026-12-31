<script>
// The panel for the tile that is picked: what it is about, what it shows of that, and for whom.
import { computed, defineAsyncComponent, ref, watch } from 'vue'

import { partName } from '@client/charts/measures.js'
import { readNumber } from '@client/search/offers.js'
import { usualWays } from '@client/server/moments.js'
import { fieldsOf } from '@client/shared/exchange.js'
import { notify } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import PanelNumber from '../kit/PanelNumber.vue'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import PanelRoles from '../kit/PanelRoles.vue'
import PanelSwitch from '../kit/PanelSwitch.vue'
import PanelText from '../kit/PanelText.vue'
import PickList from '../kit/PickList.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import NewFilter from '../screens/NewFilter.vue'
import { MOST_COLUMNS, MOST_RULES, calledSo, fitting, kindOf } from './choices.js'
import { followedFields, knownFields } from './chosen.js'
import { followable, hasTimeBefore, useFilters } from './filters.js'
import { PERIODS } from './periods.js'
import { LISTED, WHY_LOST } from './reading.js'

const HOWS = [['', t('Added up')], ['avg', t('The average')], ['min', t('The smallest')], ['max', t('The largest')]]
const TONES = [['', t('As usual')], ['success', t('Green')], ['warning', t('Yellow')], ['danger', t('Red')], ['info', t('Blue')]]
const DRAWN = [['', t('Bars')], ['line', t('A line')], ['pie', t('A pie')]]
const AGAINST = [['before', t('The time before')], ['year', t('A year earlier')]]
const NO_TIME = t('Choose under "From when" what time it is about first.')
const MOST_GOAL = 1e12 // a goal is below it: twelve digits
const ORDERS = [['', t('As it comes')], ['desc', t('The largest first')], ['asc', t('The smallest first')]]

export default {
  name: 'EditTile',
  components: { FollowFurther: defineAsyncComponent(() => import('./FollowFurther.vue')), NewFilter, PanelNumber, PanelPart, PanelPick, PanelRoles, PanelSwitch, PanelText, PickList, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const board = useSide()
    const fits = ref(null) // what its records have to choose from; null while that is not known, or is nothing for this person
    const isRuling = ref(false)
    const tile = computed(() => board.tile)
    watch(
      () => tile.value?.model,
      async (model) => {
        fits.value = null
        const all = model ? await fieldsOf(model).catch(() => null) : null // gone with its app: then only what does not need it is asked
        if (all && model === tile.value?.model) {
          fits.value = fitting(all)
        }
      },
      { immediate: true },
    )
    const tiles = computed(() => board.items.map((one) => ({ key: one.id, label: calledSo(one), icon: kindOf(one).icon, depth: 0 })))
    const furtherNames = ref({}) // what the fields one link away are called, by their paths
    watch(() => tile.value && JSON.stringify([tile.value.model, tile.value.follows]), async () => {
      const { model } = tile.value || {}
      const known = model ? await knownFields(model, followedFields(tile.value)).catch(() => ({})) : {}
      furtherNames.value = Object.fromEntries(Object.values(known).filter((field) => field.name.includes('.')).map((field) => [field.name, field.label]))
    }, { immediate: true })
    const about = computed(() => board.countable.find((one) => one.model === tile.value?.model)?.name || '')
    const orNone = (words, choices) => [['', words], ...choices]
    const parts = computed(() => fits.value.partsOf(tile.value.by).map((part) => [part, partName(part)]))
    const labelOf = (name) => fits.value.byName[name]?.label || name
    const free = computed(() => fits.value.columns.filter(([name]) => !tile.value.fields.includes(name)))

    // A period is one of some date: the first there is, until another one is chosen.
    const setPeriod = (period) => board.say({ period, date: period ? tile.value.date || fits.value.dates[0][0] : '' })
    // Dates stand one after the other, so for them no order is offered and none is kept.
    const setBy = (by) => {
      const isDate = fits.value.partsOf(by).length > 0
      board.say({ by, part: isDate ? 'month' : '', then_by: tile.value.then_by === by ? '' : tile.value.then_by, order: isDate ? '' : tile.value.order })
    }
    const setDrawn = (drawn) => board.say({ drawn, then_by: drawn === 'pie' ? '' : tile.value.then_by })
    const setColours = (by) => board.say({ then_by: by })
    const setMeasure = (measure) => board.say({ measure, how: measure ? tile.value.how : '' })
    // ---- what a number is held against ----

    const canCompare = computed(() => hasTimeBefore(tile.value, board.filters))
    const isHeld = computed(() => Boolean(tile.value.against || tile.value.goal))
    const typedGoal = ref(null) // what stands in the box as long as it is no number that can be kept
    const isNoGoal = ref(false)
    watch(() => tile.value?.id, () => {
      typedGoal.value = null
      isNoGoal.value = false
    })
    const goal = computed(() => typedGoal.value ?? (tile.value.goal || '').replace('.', usualWays().decimal))
    const sayGoal = (text) => {
      const number = text.trim() ? readNumber(text) : 0
      const isGoal = number === 0 ? !text.trim() : number !== null && number > 0 && number < MOST_GOAL && Number(number.toFixed(2)) === number
      typedGoal.value = text
      if (isGoal) {
        board.say({ goal: text.trim() ? String(number) : '', less: tile.value.less && Boolean(tile.value.against || text.trim()) }, 'goal')
      }
      return isGoal
    }
    const typeGoal = (text) => (isNoGoal.value = !sayGoal(text))
    const endGoal = () => {
      if (!isNoGoal.value) {
        typedGoal.value = null
      }
    }

    // ---- what it follows ----

    const filters = useFilters(board)
    const further = ref(null) // the filter a field one link away is looked for
    const fieldOf = (filter) => tile.value.follows?.find((line) => line.filter === filter.id)?.field || ''
    // The fields to follow it by, and the one that is followed where it is none of the tile's own.
    const waysOf = (filter) => {
      const own = followable(filter, Object.values(fits.value.byName)).map(({ name, label }) => [name, label])
      const now = fieldOf(filter)
      return [['', t('Does not follow it')], ...own, ...(now && !own.some(([name]) => name === now) ? [[now, furtherNames.value[now] || t('A field that is not there any more')]] : [])]
    }
    const rule = ({ conditions }) => {
      if (conditions.length > MOST_RULES) {
        notify(t('These are too many rules. Make fewer of them.'))
      } else {
        isRuling.value = false
        board.say({ rules: conditions })
      }
    }
    return { board, tile, tiles, fits, about, isRuling, orNone, parts, labelOf, free, setPeriod, setBy, setDrawn, setColours, setMeasure, rule, canCompare, isHeld, goal, isNoGoal, typeGoal, endGoal, filters, further, fieldOf, waysOf, AGAINST, NO_TIME, HOWS, TONES, DRAWN, ORDERS, PERIODS, LISTED, MOST_COLUMNS, WHY_LOST, t }
  },
}
</script>

<template>
  <template v-if="!tile"><p class="st-hint">{{ t('Click a tile to change it.') }}</p>
    <PickList :things="tiles" @pick="board.pick($event.key)" /></template>
  <template v-else>
    <p v-if="board.lost.includes(tile.id)" class="st-warning">{{ t('This tile cannot be shown to you.') }} {{ WHY_LOST }}</p>
    <PanelText v-if="tile.type === 'words'" :label="t('Words')" long :most="2000" :model-value="tile.text || ''" @update:model-value="board.say({text: $event}, 'text')" />
    <PanelText :label="tile.type === 'words' ? t('Heading') : t('Title')" :most="100" :model-value="tile.title || ''" :hint="about && t('Out of {0}', about)" @update:model-value="board.say({title: $event}, 'title')" />
    <template v-if="tile.type !== 'words' && fits">
      <template v-if="tile.type !== 'records'">
        <PanelPick v-if="tile.type === 'chart'" :label="t('Drawn as')" :model-value="tile.drawn === 'bar' ? '' : tile.drawn || ''" :choices="DRAWN" @update:model-value="setDrawn" />
        <PanelPick :label="t('What is counted')" listed :model-value="tile.measure || ''" :choices="orNone(t('How many there are'), fits.measures)" @update:model-value="setMeasure" />
        <PanelPick v-if="tile.measure" :label="t('Of all of them')" listed :model-value="tile.how === 'sum' ? '' : tile.how || ''" :choices="HOWS" @update:model-value="board.say({how: $event})" />
      </template>
      <PanelPick v-if="tile.type === 'number'" :label="t('Colour')" listed :model-value="tile.tone || ''" :choices="TONES" @update:model-value="board.say({tone: $event})" />
      <template v-if="tile.type === 'chart'">
        <PanelPick :label="tile.drawn === 'pie' ? t('A slice for each') : t('Along the bottom')" listed :model-value="tile.by" :choices="fits.groups" @update:model-value="setBy" />
        <PanelPick v-if="parts.length" :label="t('One for each')" listed :model-value="tile.part || 'month'" :choices="parts" @update:model-value="board.say({part: $event})" />
        <PanelPick v-if="tile.drawn !== 'pie'" :label="t('A colour for each')" listed :model-value="tile.then_by || ''" :choices="orNone(t('One colour'), fits.groups.filter(([name]) => name !== tile.by))" @update:model-value="setColours" />
        <PanelPick v-if="!parts.length" :label="t('Order')" listed :model-value="tile.order || ''" :choices="ORDERS" @update:model-value="board.say({order: $event})" />
      </template>
      <template v-if="tile.type === 'records'">
        <PanelPart :title="t('Columns')">
          <div v-for="name in tile.fields" :key="name" class="st-taken"><b>{{ labelOf(name) }}</b><button v-if="tile.fields.length > 1" type="button" class="quiet st-button" :title="t('Take it off')" @click="board.say({fields: tile.fields.filter((one) => one !== name)})"><StudioIcon name="x" :size="13" /></button></div>
          <select v-if="free.length && tile.fields.length < MOST_COLUMNS" class="st-more" :aria-label="t('Add a field')" @change="board.say({fields: [...tile.fields, $event.target.value]}), $event.target.value = ''"><option value="">{{ t('Add a field...') }}</option><option v-for="[name, label] in free" :key="name" :value="name">{{ label }}</option></select>
        </PanelPart>
        <PanelPick :label="t('In the order of')" listed :model-value="tile.sort || ''" :choices="orNone(t('As the list has them'), fits.sorts)" @update:model-value="board.say({sort: $event, down: $event ? tile.down : false})" />
        <PanelSwitch v-if="tile.sort" :label="t('The largest or latest first')" :model-value="Boolean(tile.down)" @update:model-value="board.say({down: $event})" />
        <PanelNumber :label="t('How many lines')" slides :least="3" :most="20" :model-value="tile.most || LISTED" @update:model-value="board.say({most: $event}, 'most')" />
      </template>
      <PanelPart :title="t('Which records')">
        <PanelPick v-if="fits.dates.length" :label="t('From when')" listed :model-value="tile.period || ''" :choices="PERIODS" @update:model-value="setPeriod" />
        <PanelPick v-if="tile.period" :label="t('By which date')" listed :model-value="tile.date" :choices="fits.dates" @update:model-value="board.say({date: $event})" />
        <div v-if="tile.rules" class="st-taken"><b>{{ t('Only those that fit your rules') }}</b><button type="button" class="quiet st-button" :title="t('Count all of them again')" :aria-label="t('Count all of them again')" @click="board.say({rules: []})"><StudioIcon name="x" :size="13" /></button></div>
        <button type="button" class="st-button" @click="isRuling = true"><StudioIcon name="search" /><span>{{ tile.rules ? t('Make other rules...') : t('Only some of them...') }}</span></button>
      </PanelPart>
      <PanelPart v-if="tile.type === 'number'" :title="t('Compare')" :folded="!isHeld">
        <PanelPick :label="t('Beside it')" listed :model-value="tile.against || ''" :choices="orNone(t('Nothing'), canCompare ? AGAINST : [])" :hint="canCompare ? '' : NO_TIME" @update:model-value="board.say({against: $event, less: $event || tile.goal ? tile.less : false})" />
        <PanelText :label="t('A goal')" :most="20" :model-value="goal" :hint="isNoGoal ? t('A number above 0, with at most 12 digits and 2 decimals.') : ''" @update:model-value="typeGoal" @typed="endGoal" />
        <PanelSwitch v-if="isHeld" :label="t('Less is better')" :hint="t('As with late orders or costs.')" :model-value="Boolean(tile.less)" @update:model-value="board.say({less: $event})" />
      </PanelPart>
      <PanelPart v-if="filters.length" :title="t('Follows')">
        <template v-for="filter in filters" :key="filter.id">
          <PanelPick :label="filter.name" listed :model-value="fieldOf(filter)" :choices="waysOf(filter)" @update:model-value="board.follow(filter.id, $event)" />
          <button type="button" class="st-button" @click="further = filter"><StudioIcon name="link" /><span>{{ t('By what it is linked to...') }}</span></button>
        </template>
      </PanelPart>
    </template>
    <PanelPart :title="t('Who sees it')" :folded="!tile.roles">
      <p v-if="board.areGone(tile.roles)" class="st-warning">{{ t('The roles this tile was kept to are not there any more, so nobody sees it. Choose others, or take them off.') }}</p>
      <PanelRoles :model-value="tile.roles || []" :roles="board.roles" :hint="t('Everybody who finds the dashboard and may see what this tile is about. If you add roles, only those of them who have one of the roles see it.')" @update:model-value="board.say({roles: $event})" />
    </PanelPart>
    <footer class="st-acts"><button type="button" class="st-button" @click="board.takeOff()"><StudioIcon name="trash" /><b>{{ t('Take it off') }}</b></button></footer>
    <NewFilter v-if="isRuling" :model="tile.model" :title="t('Which records?')" unnamed :go="t('Use these rules')" @close="isRuling = false" @add="rule" />
    <FollowFurther v-if="further" :filter="further" :model="tile.model" @close="further = null" @chosen="board.follow(further.id, $event), further = null" />
  </template>
</template>
