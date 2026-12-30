<script>
// The small picture of a smart button: the one its view names (icon="truck"; Odoo's names, "fa-truck", are understood too), or
// else the picture of the app that lists the records it opens, or else one for what a press does.
import { computed } from 'vue'

import { firstMenuOf, state } from '../shared/store.js'
import AppIcon from '../shared/AppIcon.vue'

const SHAPES = {
  calendar: 'M2 3.5h12V14H2zM2 6.500h12M5 2v3M11 2v3',
  chart: 'M2 14h12M4 11.500V8M8 11.500V3.500M12 11.500V6',
  clock: 'M8 2a6 6 0 1 0 0 12A6 6 0 0 0 8 2zM8 4.800V8l2.300 1.500',
  cube: 'M8 1.800l5.500 3v6.400L8 14.200l-5.500-3V4.800zM2.500 4.800L8 7.900l5.500-3.100M8 7.900v6.300',
  file: 'M4 1.800h5.200L12.500 5v9.200H4zM9 2v3.200h3.300M6 8h4.500M6 10.800h4.500',
  link: 'M6.800 9.200l2.400-2.400M7.600 4.600l1.500-1.500a2.700 2.700 0 0 1 3.800 3.800l-1.500 1.500M8.400 11.400l-1.500 1.500a2.700 2.700 0 0 1-3.800-3.800l1.500-1.500',
  list: 'M5.500 4H14M5.500 8H14M5.500 12H14M2 4h.8M2 8h.8M2 12h.8',
  money: 'M1.800 4h12.400v8H1.800zM8 6.200a1.800 1.800 0 1 0 0 3.600 1.800 1.800 0 0 0 0-3.600zM4 8h.1M12 8h.1',
  moves: 'M2 5.200h11M10.300 2.500L13 5.200l-2.700 2.700M14 10.800H3M5.700 8.100L3 10.800l2.700 2.700',
  pencil: 'M2.500 13.500l.7-3.200 7.600-7.600 2.500 2.500-7.600 7.600zM9.300 4.200l2.500 2.500',
  people: 'M6 7.500a2.400 2.400 0 1 0 0-4.800 2.400 2.400 0 0 0 0 4.800zM1.800 13.300c0-2.300 1.800-4 4.200-4s4.200 1.700 4.200 4M10.800 3a2.200 2.200 0 0 1 0 4.300M12 9.500c1.400.6 2.300 2 2.300 3.800',
  plus: 'M8 3v10M3 8h10',
  return: 'M6 3L2.500 6.500 6 10M2.500 6.500h7.300a3.700 3.700 0 0 1 0 7.400H6',
  tasks: 'M2 4l1.200 1.200L5.400 3M2 11l1.200 1.200L5.400 10M8 4.200h6M8 11.200h6',
  ticket: 'M1.800 4.500h12.400v2.200a1.400 1.400 0 0 0 0 2.700v2.100H1.800V9.400a1.400 1.400 0 0 0 0-2.700zM9.800 5v1.200M9.800 7.500v1.200M9.800 10v1.200',
  trash: 'M2.800 4.200h10.400M6 4V2.300h4V4M4 4.500l.7 9.200h6.600l.7-9.200M6.800 7v4.200M9.200 7v4.200',
  truck: 'M1.500 3.800h8.200v7H1.500zM9.700 6.300h2.700l2.100 2.200v2.300H9.700M4.300 13.200a1.300 1.300 0 1 0 0-2.600 1.300 1.300 0 0 0 0 2.600zM11.600 13.200a1.300 1.300 0 1 0 0-2.600 1.300 1.300 0 0 0 0 2.600z',
}

export default {
  name: 'StatIcon',
  components: { AppIcon },
  props: { node: Object },

  setup(props, { expose }) {
    expose({})
    const attrs = computed(() => props.node.attrs)
    const named = computed(() => (attrs.value.icon || '').replace(/^fa-/u, ''))
    const app = computed(() => {
      const { type, name } = attrs.value
      const found = !SHAPES[named.value] && type === 'linked' ? firstMenuOf(state.menus, name.slice(0, name.lastIndexOf('.'))) : null
      return found && state.menus.find((menu) => menu.id === found.root)
    })
    const shape = computed(() => SHAPES[named.value] || SHAPES[attrs.value.type === 'object' ? 'plus' : 'link'])
    return { app, shape }
  },
}
</script>

<template>
  <AppIcon v-if="app" class="smart-icon" :icon="app.icon" :name="app.name" />
  <svg v-else class="smart-icon" viewBox="0 0 16 16" aria-hidden="true"><path :d="shape" /></svg>
</template>
