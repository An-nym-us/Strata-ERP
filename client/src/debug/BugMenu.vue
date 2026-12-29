<script>
// A small bug that opens the menu of a screen's debug facts. The screen gives the entries and decides what a key opens;
// the menu groups them by part, reports the key picked and asks nothing of the server.
import { computed, nextTick, ref, watch } from 'vue'

import { groupEntries, nextMenuItem } from './debug-menu.js'
import { t } from '../shared/texts.js'
import MenuDrop from '../shared/MenuDrop.vue'

export default {
  name: 'BugMenu',
  components: { MenuDrop },
  props: { entries: { type: Array, default: () => [] } },
  emits: ['pick'],

  setup(props, { emit, expose }) {
    expose({})
    const root = ref(null)
    const button = ref(null)
    const open = ref(false)
    const groups = computed(() => groupEntries(props.entries))

    const menuItems = () => (root.value ? [...root.value.querySelectorAll('[role="menuitem"]')] : [])

    const close = (refocus) => {
      if (!open.value) {
        return
      }
      open.value = false
      if (refocus) {
        nextTick().then(() => button.value && button.value.focus())
      }
    }

    const show = (step) => {
      open.value = true
      nextTick().then(() => {
        const items = menuItems()
        const at = nextMenuItem(-1, step, items.length)
        if (at >= 0) {
          items[at].focus()
        }
      })
    }

    const move = (step) => {
      const items = menuItems()
      const at = nextMenuItem(items.indexOf(document.activeElement), step, items.length)
      if (at >= 0) {
        items[at].focus()
      }
    }

    const toggle = () => {
      if (open.value) {
        close(true)
      } else {
        show(1)
      }
    }

    const pick = (entry) => {
      close(true)
      emit('pick', entry.key)
    }

    const pressKey = (event) => {
      if (event.key === 'Escape') {
        if (open.value) {
          event.preventDefault()
          event.stopPropagation()
          close(true)
        }
        return
      }
      const step = event.key === 'ArrowDown' ? 1 : event.key === 'ArrowUp' ? -1 : 0
      if (!step) {
        return
      }
      event.preventDefault()
      if (open.value) {
        move(step)
      } else {
        show(step)
      }
    }

    watch(
      () => groups.value.length,
      (length) => {
        if (!length) {
          close(false)
        }
      },
    )
    return { t, root, button, open, groups, toggle, close, pick, pressKey }
  },
}
</script>

<template>
  <span v-if="groups.length" ref="root" class="bug-menu field-menu" @keydown="pressKey">
    <button ref="button" class="btn icon" :class="{on: open}" type="button" aria-haspopup="true" :aria-expanded="open" :title="t('Bug menu')" :aria-label="t('Bug menu')" @click="toggle">
      <svg viewBox="0 0 24 24" aria-hidden="true" focusable="false">
        <ellipse cx="12" cy="13.5" rx="4" ry="5.5" />
        <circle cx="12" cy="6.5" r="2.5" />
        <path d="M10.3 4.9 8.4 2.6M13.7 4.9l1.9-2.3M8 11.2 4.6 9.4M8.1 14.2H4M8.1 17.6l-3 2.1M16 11.2l3.4-1.8M15.9 14.2H20M15.9 17.6l3 2.1" />
      </svg>
    </button>
    <MenuDrop :open="open" :title="t('Bug menu')" look="field-list bug-list" :aria-label="t('Bug menu')" @close="close(false)">
      <template v-for="group in groups" :key="group.part">
        <span v-if="group.part" class="bug-part sp-title">{{ group.part }}</span>
        <button v-for="entry in group.entries" :key="entry.key" class="bug-entry sp-item" type="button" role="menuitem" @click="pick(entry)">
          <span class="bug-label">{{ entry.label }}</span>
          <span v-if="entry.hint" class="bug-hint">{{ entry.hint }}</span>
        </button>
      </template>
    </MenuDrop>
  </span>
</template>
