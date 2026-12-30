<script>
// Choosing the screen to arrange: the menus people know, app by app.
import { computed, ref } from 'vue'

import { state } from '@client/shared/store.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { focus } from '@client/shared/focus.js'
import { t } from '@client/shared/texts.js'

export default {
  name: 'ScreenPicker',
  directives: { focus },
  components: { StudioIcon },
  emits: ['chosen'],

  setup(_props, { expose }) {
    expose({})
    const find = ref('')
    // Every menu under an app that opens a window of records, with the menus above it: "Configuration / Teams".
    const screensOf = (menu, above = []) =>
      (menu.children || []).flatMap((child) => {
        const path = [...above, child.name]
        const own = child.action && child.action.model === 'ir.actions.act_window' ? [{ id: child.action.id, name: path.join(' / ') }] : []
        return [...own, ...screensOf(child, path)]
      })
    const apps = computed(() => {
      const asked = find.value.trim().toLowerCase()
      return state.menus
        .map((app) => ({ app, screens: screensOf(app).filter((screen) => !asked || `${app.name} ${screen.name}`.toLowerCase().includes(asked)) }))
        .filter(({ screens }) => screens.length)
    })
    return { find, apps, t }
  },
}
</script>

<template>
  <div class="st-picker">
    <label class="st-find"><StudioIcon name="search" /><input v-model="find" v-focus type="text" :placeholder="t('Find a screen')"></label>
    <p v-if="!apps.length" class="st-hint">{{ t('No screen is called that.') }}</p>
    <section v-for="{app, screens} in apps" :key="app.id">
      <h3>{{ app.name }}</h3>
      <button v-for="screen in screens" :key="screen.id + screen.name" type="button" class="st-choice" @click="$emit('chosen', String(screen.id))"><StudioIcon name="form" />{{ screen.name }}</button>
    </section>
  </div>
</template>
