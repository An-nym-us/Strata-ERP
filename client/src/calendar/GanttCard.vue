<script>
// What the card of a pressed bar says besides what the view shows: what is wrong with it, where the forecast puts it, and
// what was planned first. With a finger, where there are no arrow keys, it also has the two buttons that move it by a step.
import { computed, inject } from 'vue'

import { firstTimesOf, spanText } from './timeline.js'
import { movedText, toneOf } from './plan.js'
import { t } from '../shared/texts.js'

export default {
  name: 'GanttCard',
  props: { event: Object, trouble: Object, ghost: Object },

  setup(props, { expose }) {
    expose({})
    const { parts, movable, step, moving } = inject('gantt')
    const first = computed(() => firstTimesOf(props.event.record, parts))
    const since = computed(() => first.value && (movedText(first.value.stop, props.event.stop) || movedText(first.value.start, props.event.start)))
    const now = computed(() => moving.get(props.event.id))
    return { first, since, now, movable, step, spanText, toneOf, t }
  },
}
</script>

<template>
  <p v-if="now" class="gantt-card-now"><b>{{ spanText({...now, whole: event.whole}) }}</b></p>
  <p v-if="trouble" class="gantt-card-trouble" :class="toneOf(trouble)"><span class="gantt-sign" aria-hidden="true" />{{ trouble.text }}</p>
  <dl v-if="ghost || first">
    <template v-if="ghost"><dt>{{ t('Would move to') }}</dt><dd>{{ spanText({...ghost, whole: event.whole}) }}</dd></template>
    <template v-if="first"><dt>{{ t('First plan') }}</dt><dd>{{ spanText(first) }}<span class="gantt-since">{{ since ? t('now {0}', since) : t('as planned') }}</span></dd></template>
  </dl>
  <div v-if="movable" class="gantt-steps quick-buttons">
    <button class="btn" type="button" @click="step(event, -1)">‹ {{ t('Earlier') }}</button>
    <button class="btn" type="button" @click="step(event, 1)">{{ t('Later') }} ›</button>
  </div>
</template>
