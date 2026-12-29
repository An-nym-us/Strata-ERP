<script>
// The strip over a Gantt chart when something is late: how many are behind, what that does to the end of each project, and
// the choice to move all that is pushed back, or not now. Nothing is saved before "Move them" is pressed.
import { computed, ref } from 'vue'

import { formatNumber } from '../server/moments.js'
import { t } from '../shared/texts.js'
import { endTexts } from './plan.js'

const TOLD = 3 // so many projects are told of by name, the rest counted

export default {
  name: 'GanttStrip',
  // plan, ends: as usePlan gives them; mayMove: whether the person may move records here
  props: { plan: Object, ends: Array, mayMove: Boolean, accept: Function },
  emits: ['list', 'hide'],

  setup(props, { expose }) {
    expose({})
    const busy = ref(false)
    const count = computed(() => props.plan.behind.length)
    const later = computed(() => props.ends.filter((one) => one.to > one.stop))
    const told = computed(() => later.value.slice(0, TOLD).map((one) => {
      const [now, was] = endTexts(one.to, one.stop)
      return { id: one.id, name: one.name, now, was }
    }))
    // What waits, beyond those that are behind themselves.
    const pushed = computed(() => props.plan.moves.size - props.plan.behind.filter((id) => props.plan.moves.has(id)).length)
    const head = computed(() => {
      const { many } = props.plan
      if (!count.value) { // none is known to be past its end, but the chart could not tell of all
        return many ? t('Some may be behind') : t('What is behind is not known')
      }
      return many ? t('{0} or more are behind', formatNumber(count.value)) : count.value === 1 ? t('1 is behind') : t('{0} are behind', formatNumber(count.value))
    })
    const listed = computed(() => count.value > 0 || props.plan.many)
    const move = async () => {
      busy.value = true
      await props.accept()
      busy.value = false
    }
    return { busy, listed, later, told, pushed, head, move, formatNumber, t }
  },
}
</script>

<template>
  <section class="gantt-strip" role="status">
    <button class="gantt-behind" type="button" :title="listed ? t('Show them in a list') : null" :disabled="!listed" @click="$emit('list')"><span class="gantt-sign" aria-hidden="true" />{{ head }}</button>
    <p v-if="plan.failed" class="gantt-effects muted">{{ plan.failed }}</p>
    <p v-else-if="plan.many" class="gantt-effects muted">{{ t('Too many to show what they push back. Search for fewer.') }}</p>
    <ul v-else class="gantt-effects">
      <li v-for="one in told" :key="one.id"><b>{{ one.name }}</b>: {{ t('ends') }} <strong>{{ one.now }}</strong> <span class="muted">{{ t('instead of {0}', one.was) }}</span></li>
      <li v-if="later.length > told.length" class="muted">{{ t('and {0} more', formatNumber(later.length - told.length)) }}</li>
      <li v-if="!later.length && ends.length" class="muted">{{ ends.length === 1 ? t('{0} still ends in time.', ends[0].name) : t('No end is later for it.') }}</li>
      <li v-if="pushed" class="muted">{{ pushed === 1 ? t('1 that waits moves back') : t('{0} that wait move back', formatNumber(pushed)) }}</li>
    </ul>
    <span class="gantt-choice">
      <button v-if="mayMove && plan.moves.size" class="btn primary" type="button" :disabled="busy" @click="move">{{ plan.moves.size === 1 ? t('Move it') : t('Move them') }}</button>
      <button class="btn" type="button" :disabled="busy" @click="$emit('hide')">{{ t('Not now') }}</button>
    </span>
  </section>
</template>
