<script>
// A button that opens what can be done in a place besides the buttons in sight: the gear at the right end of the line
// above a view or a record, and on a phone what the bar at the bottom has no room for.
// `parts`: [{ title, items: [{ label, run, disabled, on, kind }] }]; parts without items are not drawn. `on` marks the
// choice there is now, `kind` a view's picture before it. The button shows a gear, or what stands inside this element.
import { computed, ref } from 'vue'
import { t } from '../shared/texts.js'
import MenuDrop from '../shared/MenuDrop.vue'
import ViewIcon from './ViewIcon.vue'

export default {
  name: 'GearMenu',
  components: { MenuDrop, ViewIcon },
  props: { parts: Array, label: String },

  setup(props, { expose }) {
    expose({})
    const open = ref(false)
    const shown = computed(() => props.parts.filter((part) => part.items.length))
    const pick = (item) => {
      open.value = false
      item.run()
    }
    return { open, shown, pick, t }
  },
}
</script>

<template>
  <span v-if="shown.length" class="field-menu gear" @keyup.esc="open = false">
    <button class="btn icon" :class="{on: open}" type="button" aria-haspopup="true" :aria-expanded="open" :title="label || t('Actions')" :aria-label="label || t('Actions')" @click="open = !open"><slot><svg viewBox="0 0 24 24" aria-hidden="true"><path d="M12 8.5a3.5 3.5 0 1 0 0 7 3.5 3.5 0 0 0 0-7zm8.4 5.1.1-1.6-.1-1.6 1.7-1.3-1.8-3.1-2 .8a8 8 0 0 0-2.7-1.6L15.300 3h-3.600l-.3 2.200a8 8 0 0 0-2.700 1.600l-2-.8-1.800 3.100 1.700 1.300-.1 1.600.1 1.600-1.700 1.300 1.800 3.100 2-.8a8 8 0 0 0 2.700 1.600l.3 2.200h3.600l.3-2.200a8 8 0 0 0 2.700-1.600l2 .8 1.800-3.100z" /></svg></slot></button>
    <MenuDrop :open="open" :title="label || t('Actions')" look="field-list gear-list" @close="open = false">
      <template v-for="(part, place) in shown" :key="place">
        <span v-if="part.title" class="sp-title">{{ part.title }}</span>
        <button v-for="(item, at) in part.items" :key="at" class="sp-item" :class="{on: item.on, danger: item.danger}" type="button" role="menuitem" :disabled="item.disabled" @click="pick(item)"><ViewIcon v-if="item.kind" :kind="item.kind" />{{ item.label }}</button>
      </template>
    </MenuDrop>
  </span>
</template>
