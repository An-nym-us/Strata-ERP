<script>
// The panel for a chart, a pivot table, a calendar, a timeline or a whole board: what it is drawn from, each a plain choice.
import { computed } from 'vue'

import { partName, partsOf } from '@client/charts/measures.js'
import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import PanelSwitch from '../kit/PanelSwitch.vue'
import { useSide } from '../kit/own-side.js'
import BoardBar from './BoardBar.vue'
import { withAttribute } from './changes.js'
import { FIGURES, changesTo, chosen, stateOf } from './figures.js'
import { shippedOf } from './naming.js'

const isOff = (value) => ['0', 'false', 'False'].includes(value)
const QUICK = { kanban: t('"New" at each column'), calendar: t('"New" by a click on a day') }

export default {
  name: 'FigureEdit',
  components: { BoardBar, PanelPart, PanelPick, PanelSwitch, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const figure = FIGURES[screen.kind]
    const state = computed(() => stateOf(screen.kind, screen.arch, screen.fields))
    const byLabel = (one, other) => one.label.localeCompare(other.label)
    const fitting = (of) => Object.values(screen.fields).filter((field) => of(field, state.value.attrs, screen.fields)).sort(byLabel).map((field) => [field.name, field.label])
    const fittingNow = computed(() => figure.choices.filter(({ when }) => !when || when(state.value, screen.fields)))
    const switches = computed(() => fittingNow.value.filter(({ on }) => on !== undefined).map((choice) => ({ ...choice, isOn: state.value.attrs[choice.name] === choice.on })))
    const choices = computed(() =>
      fittingNow.value.filter(({ on }) => on === undefined).map((choice) => ({ ...choice, value: state.value.attrs[choice.name], choices: choice.values || [...(choice.needed ? [] : [['', choice.none]]), ...fitting(choice.of)], listed: !choice.values || choice.values.length > 3 })),
    )
    const lists = computed(() =>
      figure.lists.map((list) => {
        const own = state.value.fields.map((field, at) => ({ ...field, at })).filter((field) => field.type === list.type)
        return { ...list, own: own.map((field) => ({ ...field, parts: field.interval ? partsOf(screen.fields[field.name]).map((part) => [part, partName(part)]) : [] })), free: own.length < list.most ? fitting(list.of).filter(([name]) => !own.some((field) => field.name === name)) : [] }
      }),
    )
    // From the state that was asked for last, so that quick choices do not undo each other.
    const change = (next) =>
      screen.change((changes) => changesTo(screen.kind, screen.shipped, next(stateOf(screen.kind, screen.archOf(changes), screen.fields)), screen.fields, changes))
    const setChoice = (name, value) => change((now) => chosen(screen.kind, now, name, value, screen.fields))
    const turn = (choice, isOn) => setChoice(choice.name, isOn === (choice.on === '1') ? '1' : '')
    const setField = (at, more) => change((now) => ({ ...now, fields: now.fields.map((field, nth) => (nth === at ? { ...field, ...more } : field)) }))
    const removeField = (at) => change((now) => ({ ...now, fields: now.fields.filter((_, nth) => nth !== at) }))
    const addField = (type, name) => change((now) => ({ ...now, fields: [...now.fields, { name, type, interval: figure.lists.some((list) => list.type) && partsOf(screen.fields[name]).length ? 'month' : '' }] }))
    // Something new can be begun right on the board or the calendar, without the form.
    const quick = computed(() => QUICK[screen.kind] && { label: QUICK[screen.kind], isOn: !isOff(screen.arch.attrs.quick_create) })
    const setQuick = (on) => {
      const root = screen.homeOf(screen.arch)
      const was = shippedOf(screen, root, 'quick_create')
      const value = isOff(was) === on ? (on ? '' : '0') : was
      screen.change((changes) => withAttribute(changes, root, 'quick_create', value, was))
    }
    const labelOf = (name) => (screen.fields[name] ? screen.fields[name].label : name)
    return { screen, choices, switches, lists, setChoice, turn, setField, removeField, addField, labelOf, quick, setQuick, t }
  },
}
</script>

<template>
  <PanelPick v-for="choice in choices" :key="choice.name" :label="choice.label" :model-value="choice.value" :choices="choice.choices" :listed="choice.listed" @update:model-value="setChoice(choice.name, $event)" />
  <PanelSwitch v-for="one in switches" :key="one.name" :label="one.label" :model-value="one.isOn" @update:model-value="turn(one, $event)" />
  <PanelSwitch v-if="quick" :label="quick.label" :model-value="quick.isOn" @update:model-value="setQuick" />
  <BoardBar v-if="screen.kind === 'kanban'" />
  <PanelPart v-for="list in lists" :key="list.type" :title="list.label">
    <p v-if="!list.own.length && list.none" class="st-hint">{{ list.none }}</p>
    <template v-for="(field, nth) in list.own" :key="field.at">
      <p v-if="nth && list.and" class="st-hint">{{ list.and }}</p>
      <div class="st-taken"><b>{{ labelOf(field.name) }}</b>
        <select v-if="field.parts.length" :value="field.interval" :aria-label="t('By')" @change="setField(field.at, {interval: $event.target.value})"><option v-for="[part, words] in field.parts" :key="part" :value="part">{{ words }}</option></select>
        <button type="button" class="quiet st-button" :title="t('Take it off')" @click="removeField(field.at)"><StudioIcon name="x" :size="13" /></button></div>
    </template>
    <select v-if="list.free.length" class="st-more" :aria-label="t('Add a field')" @change="addField(list.type, $event.target.value), $event.target.value = ''"><option value="">{{ t('Add a field...') }}</option><option v-for="[name, label] in list.free" :key="name" :value="name">{{ label }}</option></select>
  </PanelPart>
</template>
