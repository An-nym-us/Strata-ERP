<script>
// Translating a page: every text on it with a box for what it is in the other language, while the page shows it. A sentence that comes
// in parts stands whole above them (sentences.js). What
// stands on every page is listed for itself, since it is translated once for all of them, and so is what the website says itself.
import { computed, onBeforeUnmount, ref, watch } from 'vue'
import { PanelSwitch, StudioIcon, t, useSide } from 'studio-kit'

import OwnWords from './OwnWords.vue'
import { tagOf } from './languages.js'
import { LEFT_OUT, inSentences } from './sentences.js'

export default {
  name: 'TranslatePage',
  components: { OwnWords, PanelSwitch, StudioIcon },
  props: { language: Object },
  emits: ['done'],

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const onlyOpen = ref(false)
    const shown = ref({}) // texts that were open when the list was made: one does not vanish under the hand that translates it
    watch(() => props.language.code, site.showIn, { immediate: true })
    onBeforeUnmount(() => site.showIn(''))
    const boxFor = (whose, part) => {
      const { words } = part
      const said = site.translated(whose, words)
      return { ...part, said, isLeftOut: said === LEFT_OUT, isLong: words.length > 60 || words.includes('\n') }
    }
    const lists = computed(() =>
      [['page', t('This page')], ['shared', t('On every page')]].map(([whose, label]) => {
        const all = inSentences(site.words[whose], site.draft[whose].content).map(({ whole, parts }) => ({ whole, parts: parts.map((part) => boxFor(whose, part)) }))
        const isShown = ({ words, said }) => !onlyOpen.value || !said || shown.value[words]
        return { whose, label, count: site.words[whose].length, done: all.flatMap(({ parts }) => parts).filter((one) => one.said).length, inParts: all.some(({ whole }) => whole), all: all.filter(({ parts }) => parts.some(isShown)) }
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
    const leaveOut = (whose, words, isLeftOut) => say(whose, words, isLeftOut ? LEFT_OUT : '')
    return { site, lists, onlyOpen, say, leaveOut, choose, tagOf, t }
  },
}
</script>

<template>
  <header class="st-head"><button type="button" class="quiet st-button" @click="$emit('done')"><StudioIcon name="back" :size="16" />{{ t('Page') }}</button><b>{{ language.name }}</b></header>
  <p class="st-hint">{{ t('What you leave empty is shown as it was written. Review and publish shows the translation to everybody.') }}</p>
  <PanelSwitch :label="t('Only what is open')" :model-value="onlyOpen" @update:model-value="choose" />
  <section v-for="list in lists" :key="list.whose" class="ws-texts"><h4 class="st-label">{{ list.label }}<small class="st-hint">{{ t('{0} of {1} translated', list.done, list.count) }}</small></h4>
    <p v-if="list.inParts" class="st-hint">{{ t('A sentence with bold words or a link comes in parts. The whole sentence stands above them. If its words fit better in another part, write them there and leave this one out.') }}</p>
    <div v-for="{whole, parts} in list.all" :key="parts[0].words" :class="whole ? 'ws-sentence' : ''" :role="whole ? 'group' : null" :aria-label="whole || null">
      <p v-if="whole">{{ whole }}</p>
      <template v-for="one in parts" :key="one.words">
        <label class="st-row" :class="{open: !one.said}"><span>{{ one.words }}</span>
          <textarea v-if="one.isLong" rows="3" :lang="tagOf(language.code)" dir="auto" :disabled="one.isLeftOut" :value="one.isLeftOut ? '' : one.said" @input="say(list.whose, one.words, $event.target.value)" />
          <input v-else type="text" :lang="tagOf(language.code)" dir="auto" :disabled="one.isLeftOut" :value="one.isLeftOut ? '' : one.said" @input="say(list.whose, one.words, $event.target.value)"></label>
        <PanelSwitch v-if="one.canBeLeftOut" :label="t('Leave this part out')" :model-value="one.isLeftOut" @update:model-value="leaveOut(list.whose, one.words, $event)" />
      </template>
    </div></section>
  <OwnWords :key="language.code" :language="language" :only-open="onlyOpen" />
</template>
