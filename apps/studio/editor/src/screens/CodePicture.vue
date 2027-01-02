<script>
// A barcode with its text under it, or a QR code, as it will look on paper (codes.js). `wide`: of a QR code, in hundredths of the sheet.
// `bare`: a barcode without its text.
import { computed } from 'vue'
import { barsFor, squaresFor } from './codes.js'

export default {
  name: 'CodePicture',
  props: { kind: String, text: String, wide: { type: Number, default: 0 }, bare: Boolean },

  setup(props, { expose }) {
    expose({})
    const drawing = computed(() => (props.kind === 'qrcode' ? squaresFor(props.text) : barsFor(props.text)))
    return { drawing }
  },
}
</script>

<template>
  <span class="st-code" :class="kind"><svg :viewBox="`0 0 ${drawing.wide} ${drawing.high}`" :style="wide ? {width: `${wide}cqw`} : null" preserveAspectRatio="none" aria-hidden="true"><path :d="drawing.path" /></svg><small v-if="kind === 'barcode' && !bare">{{ text }}</small></span>
</template>
