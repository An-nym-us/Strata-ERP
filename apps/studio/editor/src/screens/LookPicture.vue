<script>
// A small picture of one way to show a field, drawn on 48 by 28 in the colours of the interface. `look`: a widget of looks.js, '' for the
// usual one, 'own' for what an app draws there. `lines` are thin, `bright` and `full` in the colour that stands out, `pale` is a ground.
const FACE = 'M24 8.5a3.5 3.5 0 100 7 3.5 3.5 0 000-7zM17.5 21a7 7 0 0113 0'
const PICTURES = {
  '': { lines: 'M4 8h40v12H4zM9 14h16', isRow: true },
  own: { lines: 'M8 5h32v18H8zM8 10h32M12 7.5h.01M15 7.5h.01', pale: 'M12 13h10v7H12z', bright: 'M27 14h9M27 19h6' },
  radio: { lines: 'M7 8.5a3.5 3.5 0 107 0 3.5 3.5 0 10-7 0M7 19.5a3.5 3.5 0 107 0 3.5 3.5 0 10-7 0M20 8.5h20M20 19.5h14', full: 'M9.5 8.5a1 1 0 102 0 1 1 0 10-2 0', isRow: true },
  priority: { full: 'M9 8.9L10.5 12.5L14.3 12.8L11.4 15.3L12.3 19L9 17L5.7 19L6.6 15.3L3.7 12.8L7.5 12.5zM24 8.9L25.5 12.5L29.3 12.8L26.4 15.3L27.3 19L24 17L20.7 19L21.6 15.3L18.7 12.8L22.5 12.5z', lines: 'M39 8.9L40.5 12.5L44.3 12.8L41.4 15.3L42.3 19L39 17L35.7 19L36.6 15.3L33.7 12.8L37.5 12.5z', isRow: true },
  state_selection: { bright: 'M15 14a9 9 0 1018 0 9 9 0 10-18 0M20 14l3 3 5-6' },
  badge: { pale: 'M12 7h24a7 7 0 010 14H12a7 7 0 010-14z', bright: 'M14 14h20' },
  statusbar: { full: 'M3 8h10l4 6-4 6H3z', lines: 'M17 8h10l4 6-4 6H17l4-6zM31 8h10l4 6-4 6H31l4-6z', isRow: true },
  percentpie: { lines: 'M15 14a9 9 0 1018 0 9 9 0 10-18 0', bright: 'M24 5a9 9 0 010 18 9 9 0 01-7.8-4.5' },
  float_time: { lines: 'M15 14a9 9 0 1018 0 9 9 0 10-18 0', bright: 'M24 9v5l3.5 2.5' },
  color_picker: { full: 'M5 14a4 4 0 108 0 4 4 0 10-8 0', pale: 'M20 14a4 4 0 108 0 4 4 0 10-8 0', lines: 'M35 14a4 4 0 108 0 4 4 0 10-8 0', isRow: true },
  many2one_avatar_user: { lines: 'M13 14a11 11 0 1022 0 11 11 0 10-22 0', bright: FACE },
  many2many_avatar_user: { lines: 'M3 14a8 8 0 1016 0 8 8 0 10-16 0M16 7.8a8 8 0 110 12.4M29 7.8a8 8 0 110 12.4', bright: 'M11 10a2.2 2.2 0 100 4.4 2.2 2.2 0 000-4.4zM7 19a5 5 0 018 0', isRow: true },
  remaining_days: { lines: 'M14 6h20v17H14zM14 11h20M19 4v4M29 4v4', bright: 'M22 14h5l-3 2.5a2.7 2.7 0 11-2.5 3.7' },
  handle: { lines: 'M18 7h26v14H18zM23 14h16', full: 'M5 9a1.3 1.3 0 102.6 0 1.3 1.3 0 10-2.6 0M10 9a1.3 1.3 0 102.6 0 1.3 1.3 0 10-2.6 0M5 14a1.3 1.3 0 102.6 0 1.3 1.3 0 10-2.6 0M10 14a1.3 1.3 0 102.6 0 1.3 1.3 0 10-2.6 0M5 19a1.3 1.3 0 102.6 0 1.3 1.3 0 10-2.6 0M10 19a1.3 1.3 0 102.6 0 1.3 1.3 0 10-2.6 0', isRow: true },
  avatar: { lines: 'M13 14a11 11 0 1022 0 11 11 0 10-22 0M27 10h.01', bright: 'M15 19l6-6 4 4 3-3 5 4' },
}

export default {
  name: 'LookPicture',
  props: { look: String },

  setup(_props, { expose }) {
    expose({})
    return { PICTURES }
  },
}
</script>

<template>
  <svg class="st-look-picture" :class="{'is-row': PICTURES[look]?.isRow}" viewBox="0 0 48 28" width="48" height="28" aria-hidden="true">
    <template v-for="kind in ['pale', 'lines', 'full', 'bright']" :key="kind"><path v-if="PICTURES[look]?.[kind]" :class="kind" :d="PICTURES[look][kind]" /></template>
  </svg>
</template>
