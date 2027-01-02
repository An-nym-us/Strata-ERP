<script>
// What a search can be given beside fields, filters by rules and groupings: a line between filters, and a filter by one of the days of
// its records. The client offers a few days by itself only while a search has none of its own: with the first one they can be kept.
import { computed, ref } from 'vue'

import { t } from '@client/shared/texts.js'
import PanelSwitch from '../kit/PanelSwitch.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { takeUp } from '../kit/dragging.js'
import { useSide } from '../kit/own-side.js'
import { newName } from './changes.js'
import { pictureFor } from './fields.js'
import { addDay, daysOf, offeredByItself } from './searching.js'

export default {
  name: 'SearchParts',
  components: { PanelSwitch, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const line = () => ({ tag: 'separator', name: newName() })
    const takeLine = (event) => takeUp(event, screen.dragNew(line(), t('Line between filters')))
    const isAsking = ref(false)
    const days = computed(() => daysOf(screen.fields))
    const offered = computed(() => offeredByItself(screen, screen.arch))
    const keeps = ref(true)
    const add = (day) => {
      isAsking.value = false
      addDay(screen, day, keeps.value)
    }
    return { screen, line, takeLine, isAsking, days, offered, keeps, add, pictureFor, t }
  },
}
</script>

<template>
  <button v-if="days.length" type="button" class="st-choice" :aria-expanded="isAsking" @click="isAsking = !isAsking"><StudioIcon name="clock" />{{ t('Filter by a date...') }}</button>
  <template v-if="isAsking">
    <p class="st-hint">{{ t('People choose a month, a quarter or a year. Of which day?') }}</p>
    <PanelSwitch v-if="offered.length" v-model="keeps" :label="t('Keep the dates that are offered now')" :hint="offered.map((one) => one.label).join(', ')" />
    <button v-for="day in days" :key="day.name" type="button" class="st-choice" @click="add(day.name)"><StudioIcon :name="pictureFor(day)" />{{ day.label }}</button>
  </template>
  <button type="button" class="st-choice" @pointerdown="takeLine" @click="screen.add(line())"><StudioIcon name="line" />{{ t('A line between filters') }}</button>
</template>
