<script>
// Entries of an app's menu under each other: what a list of the bar, its "More" and a phone's menu sheet hold. An entry with
// others under it is the title over them, however deep it stands: all that can be opened can be reached.
import MenuEntry from './MenuEntry.vue'

export default {
  name: 'MenuList',
  components: { MenuEntry },
  props: { menus: Array, root: Object, current: Function },

  setup(_props, { expose }) {
    expose({})
  },
}
</script>

<template>
  <template v-for="menu in menus" :key="menu.id">
    <div v-if="menu.children.length" class="menu-group">
      <span class="sp-title">{{ menu.name }}</span>
      <MenuList :menus="menu.children" :root="root" :current="current" />
    </div>
    <MenuEntry v-else class="bar-drop-item" :class="{on: current(menu)}" :menu="menu" :root="root" />
  </template>
</template>
