<script>
// The panel for what is picked on a search, beside what every part of a screen has: the rules of a filter of an app, how far a filter by a
// date of Studio's own reaches, and what a line between filters does.
import { computed } from 'vue'

import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import { useSide } from '../kit/own-side.js'
import { madeAs, remade, withRules } from './changes.js'
import FilterRules from './FilterRules.vue'
import { isOpen } from './naming.js'
import { keyOf } from './places.js'
import { filtersOn, isIdle, isLine, rulesAt, takeToEnd } from './searching.js'

const FARTHEST = 24 // months or years from now, as the client and the server have it

export default {
  name: 'SearchPicked',
  components: { FilterRules, PanelPart },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const node = computed(() => (screen.kind === 'search' ? screen.pickedNode() : null))
    // The rules of an app's filter, which its own windows may start with.
    const rules = computed(() => (node.value && isOpen(screen, screen.picked, 'look') ? rulesAt(screen, screen.picked) : null))
    const starts = computed(() => (rules.value ? [...new Set(screen.starts.filter((one) => one.filter === screen.picked.name).map((one) => one.window))] : []))
    const setRules = (conditions) => {
      const { picked } = screen
      screen.change((changes) => withRules(changes, picked, conditions))
    }
    // The months and the years a filter by a date offers: [how many back, how many ahead].
    const reaches = computed(() => {
      const made = node.value && madeAs(screen.homes, screen.picked)
      const words = { months: t('Months offered: from'), years: t('Years offered: from') }
      return made?.date ? Object.entries(words).map(([unit, label]) => ({ unit, label, back: Math.abs(made[unit][0]), ahead: made[unit][1] })) : []
    })
    const setReach = (unit, isAhead, { target }) => {
      const { picked } = screen
      const said = Math.round(Number(target.value))
      if (target.value === '' || !(said >= 0 && said <= FARTHEST)) {
        return
      }
      screen.change((changes) => {
        const made = madeAs(changes, picked)
        return remade(changes, picked, { [unit]: isAhead ? [made[unit][0], said] : [0 - said, made[unit][1]] })
      }, `${unit} ${isAhead} ${keyOf(picked)}`)
    }
    const line = computed(() => (node.value && isLine(node.value) ? { isIdle: isIdle(screen.arch, node.value), isLast: filtersOn(screen.arch).at(-1) === node.value, isApps: !screen.picked.added } : null))
    return { screen, rules, starts, setRules, reaches, setReach, line, takeToEnd, keyOf, FARTHEST, t }
  },
}
</script>

<template>
  <FilterRules v-if="rules" :key="keyOf(screen.picked)" :model="screen.model" :conditions="rules.conditions" :changed="rules.isChanged" :starts="starts" @remake="setRules($event.conditions)" @ship="setRules(null)" />
  <PanelPart v-if="reaches.length" :title="t('More')" folded>
    <p v-for="one in reaches" :key="one.unit" class="st-reach">{{ one.label }}
      <input type="number" min="0" :max="FARTHEST" step="1" :value="one.back" :aria-label="`${one.label} ${t('back')}`" @input="setReach(one.unit, false, $event)"> {{ t('back to') }}
      <input type="number" min="0" :max="FARTHEST" step="1" :value="one.ahead" :aria-label="`${one.label} ${t('ahead')}`" @input="setReach(one.unit, true, $event)"> {{ t('ahead') }}</p>
    <p class="st-hint">{{ t('Quarters are always offered.') }}</p>
  </PanelPart>
  <template v-if="line">
    <p class="st-hint">{{ t('Of filters on the same side of a line, any one is enough. Across a line, both must hold.') }}</p>
    <p v-if="line.isIdle" class="st-hint">{{ t('This line parts nothing where it is.') }}</p>
    <template v-if="line.isApps">
      <p class="st-hint">{{ t("This line is the app's. Move it to the end, and it parts nothing.") }}</p>
      <button type="button" class="st-button" :disabled="line.isLast" @click="takeToEnd(screen)">{{ t('Move to the end') }}</button>
    </template>
  </template>
</template>
