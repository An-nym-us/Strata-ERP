<script>
// The line above a screen that others change after Studio: who does, and with "Show me" what of it, pointed out on the screen.
import { computed } from 'vue'

import { debugMode } from '@client/debug/debug-mode.js'
import AppIcon from '@client/shared/AppIcon.vue'
import { t } from '@client/shared/texts.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'

export default {
  name: 'LaterLine',
  components: { AppIcon, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const apps = computed(() => [...new Set(screen.later.views.map((view) => view.app))])
    // What is decided later of what stands on the screen, and what is no longer there to be pointed at.
    const lines = computed(() => [...screen.later.decided.keys()].map((node) => screen.homeOf(node)).filter(Boolean).flatMap((home) => screen.decidedLines(home).map((line) => ({ ...line, key: `${JSON.stringify(home)} ${line.app}`, name: screen.nameNow(home), home }))))
    // Said where there is no line: what is changed may be no element that can be picked.
    const instead = computed(() => (screen.later.decided.size ? t('It changes parts of this screen that cannot be arranged in Studio.') : t('It only adds things of its own; nothing you arrange is changed.')))
    return { screen, apps, lines, instead, debugMode, t }
  },
}
</script>

<template>
  <section class="st-comes-after">
    <AppIcon v-for="app in apps" :key="app" :name="app" />
    <span>{{ apps.length === 1 ? t('{0} changes this screen after you.', apps[0]) : t('These change this screen after you: {0}.', apps.join(', ')) }}</span>
    <button type="button" class="st-button" :aria-expanded="screen.showingLater" @click="screen.showingLater = !screen.showingLater"><StudioIcon name="eye" />{{ screen.showingLater ? t('That will do') : t('Show me') }}</button>
    <ul v-if="screen.showingLater"><li v-for="line in lines" :key="line.key"><button type="button" class="st-choice" @click="screen.picked = line.home"><b>{{ line.name }}</b><small>{{ line.app }}: {{ line.words }}</small></button></li>
      <li v-if="!lines.length" class="st-hint">{{ instead }}</li></ul>
    <ol v-if="screen.showingLater && debugMode.on" class="st-order"><li>{{ t('The apps') }}</li><li>{{ t('Studio') }}</li><li v-for="(view, nth) in screen.later.views" :key="nth">{{ view.app }}<small v-if="view.name">{{ view.name }}</small></li></ol>
  </section>
</template>
