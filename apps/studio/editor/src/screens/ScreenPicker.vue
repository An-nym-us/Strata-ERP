<script>
// Choosing the screen to arrange: the menus people know, app by app.
import { computed, ref } from 'vue'

import { state } from '@client/shared/store.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { finds } from '../kit/finding.js'
import { focus } from '@client/shared/focus.js'
import { t } from '@client/shared/texts.js'
import { screensOf } from './buttons.js'

export default {
  name: 'ScreenPicker',
  directives: { focus },
  components: { StudioIcon },
  emits: ['chosen'],

  setup(_props, { emit, expose }) {
    expose({})
    const find = ref('')
    const apps = computed(() => state.menus.map((app) => ({ app, screens: screensOf(app).filter((screen) => finds(find.value, app.name, screen.name)) })).filter(({ screens }) => screens.length))
    // Enter opens the first of those that were found.
    const openFirst = (event) => {
      if (find.value.trim() && apps.value.length && !event.isComposing) {
        emit('chosen', String(apps.value[0].screens[0].id))
      }
    }
    return { find, apps, openFirst, t }
  },
}
</script>

<template>
  <div class="st-picker">
    <label class="st-find"><StudioIcon name="search" /><input v-model="find" v-focus type="text" :placeholder="t('Find a screen')" @keydown.enter="openFirst"></label>
    <p v-if="!apps.length" class="st-hint">{{ t('No screen is called that.') }}</p>
    <section v-for="{app, screens} in apps" :key="app.id">
      <h3>{{ app.name }}</h3>
      <button v-for="screen in screens" :key="screen.id + screen.name" type="button" class="st-choice" @click="$emit('chosen', String(screen.id))"><StudioIcon name="form" />{{ screen.name }}</button>
    </section>
  </div>
</template>
