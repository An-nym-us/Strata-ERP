<script>
// Something of the bar that opens a list: pointed at on a computer, a sheet from the bottom on a phone, where nothing can be
// pointed at. What is chosen in the sheet closes it; a tick box does not (several may be ticked).
import { ref, watch } from 'vue'
import { useRoute } from 'vue-router'

import { device } from '../shared/device.js'
import DialogBox from '../shared/DialogBox.vue'

const CHOICES = '.bar-drop-item, .notice, .company-name:is(button)'

export default {
  name: 'BarDrop',
  components: { DialogBox },
  props: { title: String },
  emits: ['look'],

  // it is about to be read
  setup(props, { emit, expose }) {
    expose({})
    const open = ref(false)
    const press = () => {
      if (device.phone) {
        open.value = true
        emit('look')
      }
    }
    const route = useRoute()
    watch(() => route.fullPath, () => (open.value = false))
    const chosen = (event) => event.target.closest(CHOICES) && (open.value = false)
    return { device, open, press, chosen }
  },
}
</script>

<template>
  <div class="bar-drop" @mouseenter="device.phone || $emit('look')" @focusin.once="device.phone || $emit('look')" @click="press">
    <slot name="head" />
    <div v-if="!device.phone" class="bar-drop-list"><slot /></div>
    <DialogBox v-else-if="open" :title="title" @close="open = false"><div class="sheet-menu" @click="chosen"><slot /></div></DialogBox>
  </div>
</template>
