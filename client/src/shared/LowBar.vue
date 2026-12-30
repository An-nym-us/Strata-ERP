<script>
// Where a screen's main buttons stand: in their own place on a computer, and on a phone in the one bar at the bottom of
// the screen (App.vue), within reach of the thumb. A screen writes its buttons once, inside this.
import { device } from './device.js'

export default {
  name: 'LowBar',

  setup(_props, { expose }) {
    expose({})
    return { device }
  },
}
</script>

<template><teleport defer to="#low-bar" :disabled="!device.phone"><slot /></teleport></template>
