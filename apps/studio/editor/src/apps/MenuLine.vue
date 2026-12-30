<script>
// One entry of the menu on the page of the editor. One that came with the app has a lock.
import { t } from '@client/shared/texts.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'

export default {
  name: 'MenuLine',
  components: { StudioIcon },
  props: { line: Object },

  setup(_props, { expose }) {
    expose({})
    return { side: useSide(), t }
  },
}
</script>

<template>
  <button type="button" class="st-app-line" :class="{own: line.entry, picked: line.key === side.picked}" :disabled="side.looking" :aria-pressed="line.key === side.picked" :title="line.entry ? '' : t('It belongs to {0}', side.name)" @click="side.pick(line.key)">
    <StudioIcon v-if="!line.entry && !side.looking" name="lock" :size="12" />{{ side.called(line) }}<StudioIcon v-if="line.entry?.roles && !side.looking" name="eye" :size="12" /><i v-if="line.holds || line.children.length" aria-hidden="true" /></button>
</template>
