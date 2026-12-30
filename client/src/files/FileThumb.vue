<script>
// A file as a small drawing: a picture shows itself, anything else a page with the end of its name on it.
import { addressOf, endingOf, sortOf } from './files.js'

export default {
  name: 'FileThumb',
  props: { file: Object },

  setup(_props, { expose }) {
    expose({})
    return { addressOf, endingOf, sortOf }
  },
}
</script>

<template>
  <img v-if="sortOf(file) === 'picture'" class="thumb" :src="addressOf(file, 'small')" :alt="file.name" loading="lazy" draggable="false">
  <span v-else class="thumb thumb-page" :class="sortOf(file)" aria-hidden="true">
    <svg viewBox="0 0 40 48"><path class="sheet" d="M5 1h21l9 9v34a3 3 0 0 1-3 3H8a3 3 0 0 1-3-3z" /><path class="fold" d="M26 1v7a2 2 0 0 0 2 2h7z" /><path v-if="sortOf(file) === 'video' || sortOf(file) === 'sound'" class="sign" d="M15 17l12 7-12 7z" /><path v-else class="lines" d="M11 18h18M11 23h18M11 28h11" /></svg>
    <b>{{ endingOf(file.name) }}</b>
  </span>
</template>
