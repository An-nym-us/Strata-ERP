<script>
// A ring that is filled for a share between 0 and 1. What stands inside it (a job's tick or cross) is given to it.
export default {
  name: 'ShareRing',
  props: { share: { type: Number, default: 0 } },

  setup(_props, { expose }) {
    expose({})
  },
}
</script>

<template>
  <svg class="ring" viewBox="0 0 40 40" aria-hidden="true">
    <circle class="ring-track" cx="20" cy="20" r="16" />
    <circle v-if="share > 0" class="ring-done" cx="20" cy="20" r="16" pathLength="100" :stroke-dasharray="`${Math.min(share, 1) * 100} 100`" />
    <slot />
  </svg>
</template>
