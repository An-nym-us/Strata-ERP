<script>
// What more people see, and what is gone, once something is as its app ships it again: a list of each, where there is anything.
// `told`: as takenOff in as-shipped.js gives it.
import { computed } from 'vue'

import { t } from '@client/shared/texts.js'

export default {
  name: 'TakenOff',
  props: { told: Object },

  setup(props, { expose }) {
    expose({})
    const lists = computed(() =>
      [
        { key: 'seen', words: t('Seen by more people then:'), ...props.told.seen },
        { key: 'gone', words: t('Gone from the screen then:'), ...props.told.gone },
      ].filter((one) => one.names.length))
    return { lists, t }
  },
}
</script>

<template>
  <template v-for="list in lists" :key="list.key">
    <p class="st-hint">{{ list.words }}</p>
    <ul class="st-names"><li v-for="name in list.names" :key="name">{{ name }}</li><li v-if="list.more">{{ t('and {0} more', list.more) }}</li></ul>
  </template>
</template>
