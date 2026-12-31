<script>
// A number that is worked out of others on the dashboard. It looks as any number, says what it is made of where it has no title, and opens
// nothing, as there are no records that are behind it alone.
import { computed } from 'vue'

import { t } from '@client/shared/texts.js'
import NumberTile from './NumberTile.vue'
import { useNumbers } from './numbers.js'

export default {
  name: 'SumTile',
  components: { NumberTile },
  // said: { value, ways }, as summed in sums.js gives them
  props: { tile: Object, said: Object, narrowed: Boolean },

  setup(props, { expose }) {
    expose({})
    const numbers = useNumbers()
    const shown = computed(() => {
      const { value, ways } = props.said
      return { value, ways, measure: { label: numbers.wordsOf(props.tile) }, time: '', compared: null, note: value === null ? t('It cannot be worked out right now.') : '' }
    })
    return { shown }
  },
}
</script>

<template>
  <NumberTile :tile="tile" :said="shown" :narrowed="narrowed" />
</template>
