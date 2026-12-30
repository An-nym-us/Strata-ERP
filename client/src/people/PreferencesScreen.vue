<script>
// "Preferences", for everyone: the person's own settings (colours, how dates and numbers read,
// their time zone), drawn like the Settings screen from res.users.settings' view.
import { shallowRef, watch } from 'vue'

import { session } from '../server/api.js'
import { loadViews } from '../shared/store.js'
import { t } from '../shared/texts.js'
import SettingsView from '../settings/SettingsView.vue'

export default {
  name: 'PreferencesScreen',
  components: { SettingsView },

  setup(_props, { expose }) {
    expose({})
    const loaded = shallowRef(null) // { lang, screens }: drawn anew only once they have come in a newly chosen language
    const problem = shallowRef('')
    watch(
      () => session.lang,
      async (lang) => {
        problem.value = ''
        try {
          const screens = await loadViews('res.users.settings', [[false, 'form']])
          if (session.lang === lang) {
            loaded.value = { lang, screens }
          }
        } catch (failure) {
          if (session.lang === lang) {
            problem.value = failure.message
          }
        }
      },
      { immediate: true },
    )
    return { loaded, problem, t }
  },
}
</script>

<template>
  <div v-if="problem" class="empty"><p class="empty-title">{{ problem }}</p></div>
  <div v-else-if="!loaded" class="empty">{{ t('Cooking...') }}</div>
  <SettingsView v-else :key="loaded.lang" model="res.users.settings" :screens="loaded.screens" :title="t('Preferences')" />
</template>
