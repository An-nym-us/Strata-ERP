<script>
// Translating a page: every text on it with a box for what it is in the other language, while the page shows it. What
// stands on every page is listed for itself, since it is translated once for all of them.
import { computed, onBeforeUnmount, ref, watch } from 'vue'
import { PanelSwitch, StudioIcon, t, useSide } from 'studio-kit'

export default {
  name: 'TranslatePage',
  components: { PanelSwitch, StudioIcon },
  props: { language: Object },
  emits: ['done'],

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const onlyOpen = ref(false)
    const shown = ref({}) // texts that were open when the list was made: one does not vanish under the hand that translates it
    watch(() => props.language.code, site.showIn, { immediate: true })
    onBeforeUnmount(() => site.showIn(''))
    const lists = computed(() =>
      [['page', t('This page')], ['shared', t('On every page')]].map(([whose, label]) => {
        const all = site.words[whose].map((words) => ({ words, said: site.translated(whose, words), isLong: words.length > 60 || words.includes('\n') }))
        return { whose, label, count: all.length, done: all.filter((one) => one.said).length, all: all.filter((one) => !onlyOpen.value || !one.said || shown.value[one.words]) }
      }),
    )
    const say = (whose, words, said) => {
      shown.value[words] = true
      site.translate(whose, words, said)
    }
    const choose = (on) => {
      shown.value = {}
      onlyOpen.value = on
    }
    return { site, lists, onlyOpen, say, choose, t }
  },
}
</script>

<template>
  <header class="st-head"><button type="button" class="quiet st-button" @click="$emit('done')"><StudioIcon name="back" :size="16" />{{ t('Page') }}</button><b>{{ language.name }}</b></header>
  <p class="st-hint">{{ t('What you leave empty is shown as it was written. Review and publish shows the translation to everybody.') }}</p>
  <PanelSwitch :label="t('Only what is open')" :model-value="onlyOpen" @update:model-value="choose" />
  <section v-for="list in lists" :key="list.whose" class="ws-texts"><h4 class="st-label">{{ list.label }}<small class="st-hint">{{ t('{0} of {1} translated', list.done, list.count) }}</small></h4>
    <label v-for="one in list.all" :key="one.words" class="st-row" :class="{open: !one.said}"><span>{{ one.words }}</span>
      <textarea v-if="one.isLong" rows="3" :lang="language.code.replace('_', '-')" dir="auto" :value="one.said" @input="say(list.whose, one.words, $event.target.value)" />
      <input v-else type="text" :lang="language.code.replace('_', '-')" dir="auto" :value="one.said" @input="say(list.whose, one.words, $event.target.value)"></label></section>
</template>
