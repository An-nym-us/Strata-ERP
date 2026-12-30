<script>
// One entry of the current app's menu, in the bar or in a phone's menu sheet: a link to what it opens, or a button where
// it runs something, goes to an address or shows a screen of the client instead of opening records.
import { computed } from 'vue'

import { followMenu } from '../shared/actions.js'
import { menuRoute } from '../shared/store.js'
import { RouterLink } from 'vue-router'

export default {
  name: 'MenuEntry',
  components: { RouterLink },
  props: { menu: Object, root: Object },

  setup(props, { expose }) {
    expose({})
    // The menus are read again after a change of the settings or the language, and an entry may open something else then.
    const doesSomething = computed(() => Boolean(props.menu.action && props.menu.action.model !== 'ir.actions.act_window'))
    const target = computed(() => menuRoute(props.menu, props.root.id))
    return { doesSomething, target, followMenu }
  },
}
</script>

<template>
  <button v-if="doesSomething" type="button" @click="followMenu(menu.action, root.id)">{{ menu.name }}</button>
  <RouterLink v-else-if="target" :to="target">{{ menu.name }}</RouterLink>
</template>
