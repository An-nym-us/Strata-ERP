<script>
// The bar over each column of a board: what it counts, a colour for each of its values, and a number that is added up beside it.
import { computed } from 'vue'

import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import { useSide } from '../kit/own-side.js'
import { MOST_TONES, TONES, adds, barFields, barOn, isPaintable, newTones, withBar } from './figures.js'

export default {
  name: 'BoardBar',
  components: { PanelPart, PanelPick },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const bar = computed(() => barOn(screen.arch, screen.fields))
    const asPairs = (fields) => fields.map(({ name, label }) => [name, label]).sort(([, one], [, other]) => one.localeCompare(other))
    const offered = computed(() => barFields(screen.fields))
    const isKnown = (name) => offered.value.some((field) => field.name === name)
    // What an app counts there that nobody could choose here is said all the same.
    const choices = computed(() => {
      const named = [barOn(screen.shipped, screen.fields), bar.value].filter((one) => one && !isKnown(one.field)).map((one) => screen.fields[one.field])
      return [['', t('No bar')], ...asPairs([...offered.value, ...new Set(named)])]
    })
    const sums = computed(() => [['', t('How many there are')], ...asPairs(Object.values(screen.fields).filter(adds))])
    const values = computed(() => {
      const { field, tones } = bar.value && isKnown(bar.value.field) ? bar.value : { field: '', tones: {} }
      const isFull = Object.keys(tones).length >= MOST_TONES
      return (screen.fields[field]?.selection || []).map(({ value, label }) => ({ value, label, tone: tones[value] || '', isOff: !isPaintable(value) || (isFull && !tones[value]) }))
    })

    // From the bar that was asked for last, so that quick choices do not undo each other.
    const change = (next) => screen.change((changes) => withBar(changes, screen.shipped, screen.fields, next(barOn(screen.archOf(changes), screen.fields))))
    // Going back to what the app counts brings back its colours.
    const count = (name) =>
      change((now) => {
        const own = barOn(screen.shipped, screen.fields)
        if (!name) {
          return null
        }
        return own?.field === name ? own : { field: name, tones: newTones(screen.fields[name]), sum: now?.sum || '' }
      })
    const paint = (value, tone) => change((now) => ({ ...now, tones: Object.fromEntries([...Object.entries(now.tones).filter(([one]) => one !== value), ...(tone ? [[value, tone]] : [])]) }))
    const addUp = (sum) => change((now) => ({ ...now, sum }))
    return { bar, choices, sums, values, count, paint, addUp, MOST_TONES, TONES, t }
  },
}
</script>

<template>
  <PanelPart v-if="choices.length > 1" :title="t('A bar over each column')">
    <PanelPick :label="t('It counts')" :model-value="bar ? bar.field : ''" :choices="choices" listed @update:model-value="count" />
    <div v-for="one in values" :key="one.value" class="st-taken st-toned"><i class="st-tone" :class="one.tone" /><b>{{ one.label }}</b>
      <select :value="one.tone" :disabled="one.isOff" :aria-label="t('Colour of {0}', one.label)" @change="paint(one.value, $event.target.value)"><option v-for="[tone, words] in TONES" :key="tone" :value="tone">{{ words }}</option></select></div>
    <p v-if="values.length > MOST_TONES" class="st-hint">{{ t('{0} of them can have a colour, the others are grey.', MOST_TONES) }}</p>
    <PanelPick v-if="values.length" :label="t('The number above a column')" :model-value="bar.sum" :choices="sums" listed @update:model-value="addUp" />
  </PanelPart>
</template>
