<script>
// One thing readers can choose, `filter` as completed() gives it, in the panel of the dashboard: its name and what it is, and pressed what
// can be said about it.
import { computed, ref } from 'vue'

import { t } from '@client/shared/texts.js'
import PanelPick from '../kit/PanelPick.vue'
import PanelText from '../kit/PanelText.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import { ME, isCounted, kindOfFilter, wordsFor } from './chosen.js'
import { isFollowing } from './filters.js'
import { PERIODS } from './periods.js'

export default {
  name: 'FilterLine',
  components: { PanelPick, PanelText, StudioIcon },
  props: { filter: Object },

  setup(props, { expose }) {
    expose({})
    const board = useSide()
    const isOpen = ref(false)
    const kind = computed(() => kindOfFilter(props.filter))
    const own = computed(() => board.filters.find((one) => one.id === props.filter.id) || props.filter) // as it is in the draft at this moment
    // What it can begin with; a single record cannot be, as its name would be told to those who may not see it.
    const starts = computed(() => {
      const none = ['', wordsFor(props.filter, '')]
      if (props.filter.kind === 'date') {
        return [none, ...PERIODS.slice(1)]
      }
      if (props.filter.kind === 'link') {
        return props.filter.model === 'res.users' ? [none, [ME, t('Whoever is looking')]] : []
      }
      return props.filter.choices.length ? [none, ...props.filter.choices] : []
    })
    const counted = computed(() => board.items.filter(isCounted))
    const many = computed(() => counted.value.filter((tile) => isFollowing(tile, props.filter.id)).length)
    const change = (more, key = '') => board.sayOfFilter(props.filter.id, more, key)
    return { board, isOpen, kind, own, starts, counted, many, change, t }
  },
}
</script>

<template>
  <div>
    <div class="ds-said st-taken"><button type="button" class="st-choice" :aria-expanded="isOpen" @click="isOpen = !isOpen"><StudioIcon :name="kind.icon" :size="15" />{{ filter.name }}<small class="st-hint">{{ kind.label }}</small></button><button type="button" class="quiet st-button" :title="t('Take it off')" :aria-label="t('Take it off')" @click="board.takeFilterOff(filter.id)"><StudioIcon name="x" :size="13" /></button></div>
    <p v-if="!many" class="st-warning">{{ t('No tile follows it, so readers do not see it.') }}</p>
    <p v-else-if="!filter.isKnown" class="st-warning">{{ t('What it is about is not there any more.') }}</p>
    <template v-if="isOpen">
      <PanelText :label="t('Called')" :most="60" :model-value="own.label || ''" :placeholder="filter.name" @update:model-value="change({label: $event}, 'label')" />
      <PanelPick v-if="starts.length" :label="t('To begin with')" listed :model-value="own.start || ''" :choices="starts" @update:model-value="change({start: $event})" />
      <p class="st-hint">{{ t('Tiles that follow: {0} of {1}', many, counted.length) }}</p>
    </template>
  </div>
</template>
