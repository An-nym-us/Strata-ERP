<script>
// What a button opens to choose from: a small list under it on a computer, a sheet from the bottom on a phone. It stands
// beside its button in one element; a press outside that element closes it.
import { onBeforeUnmount, ref, watch } from 'vue'

import { device } from './device.js'
import DialogBox from './DialogBox.vue'

export default {
  name: 'MenuDrop',
  components: { DialogBox },
  inheritAttrs: false,
  // title: what the sheet is called; look: the class of the list on a computer
  props: { open: Boolean, title: String, look: { type: String, default: 'field-list' } },
  emits: ['close'],

  setup(props, { emit, expose }) {
    expose({})
    const list = ref(null)
    const away = (event) => {
      const place = list.value && list.value.parentElement
      if (place && !place.contains(event.target)) {
        emit('close')
      }
    }
    const listen = (on) => window[on ? 'addEventListener' : 'removeEventListener']('pointerdown', away, true)
    watch(() => props.open && !device.phone, listen)
    onBeforeUnmount(() => listen(false))
    return { list, device }
  },
}
</script>

<template>
  <template v-if="device.phone">
    <DialogBox v-if="open" :title="title" @close="$emit('close')">
      <div class="sheet-menu" role="menu" v-bind="$attrs"><slot /></div>
    </DialogBox>
  </template>
  <transition v-else name="drop"><span v-if="open" ref="list" :class="look" role="menu" v-bind="$attrs"><slot /></span></transition>
</template>
