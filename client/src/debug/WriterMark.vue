<script>
// Who wrote an element of a screen, as a small mark: the app whose view it stands in, or the people of this database.
import { computed } from 'vue'

import { t } from '../shared/texts.js'

const COLOURS = 6 // of the chart's series, one app always the same

export default {
  name: 'WriterMark',
  props: { writer: { type: Object, required: true } },

  // view-marks.js, writersOf
  setup(props, { expose }) {
    expose({})
    const word = computed(() => (props.writer.own ? t('Changed here') : props.writer.app || t('Made from the fields')))
    const title = computed(() => (props.writer.own ? t('Line {0} of the changes', props.writer.line) : props.writer.name ? t('{0}, line {1}', props.writer.name, props.writer.line) : word.value))
    const tint = computed(() => `var(--series-${([...props.writer.app].reduce((sum, letter) => sum + letter.charCodeAt(0), 0) % COLOURS) + 1})`)
    return { word, title, tint }
  },
}
</script>

<template><span class="writer-mark" :class="{own: writer.own}" :style="{'--tint': tint}" :title="title">{{ word }}</span></template>
