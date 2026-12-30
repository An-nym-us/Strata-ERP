<script>
// What the website itself says in one language, each with a box for other words: buttons, what a form complains about, what
// stands where there is no page. An empty box leaves what stands in it in grey.
import { computed, ref } from 'vue'
import { PanelPart, t, useSide } from 'studio-kit'

import { tagOf } from './languages.js'
import { LONGEST, ownWordsIn } from './own-words.js'

export default {
  name: 'OwnWords',
  components: { PanelPart },
  props: { language: Object, onlyOpen: Boolean },

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const touched = ref({}) // words that were given one here: they stay in the list of what is open
    const all = computed(() => ownWordsIn(site, props.language.code))
    const open = computed(() => all.value.filter((one) => one.isOpen).length)
    const list = computed(() => all.value.filter((one) => !props.onlyOpen || one.isOpen || touched.value[one.words]))
    const say = (words, said) => {
      touched.value[words] = true
      site.giveOwnWord(words, said, props.language.code)
    }
    return { LONGEST, open, list, say, tagOf, t }
  },
}
</script>

<template>
  <PanelPart v-if="list.length" :title="t('Small words of the website')" folded>
    <p class="st-hint">{{ t('What the website itself says: on its buttons, in forms, and where there is no page. Leave a box empty to keep what stands in it in grey.') }}</p>
    <p class="st-hint">{{ t('"{0}" stands for what is filled in there, such as the name of a question.', '{0}') }}</p>
    <p v-if="open" class="st-hint">{{ t('Still in English: {0}', open) }}</p>
    <div class="ws-texts"><label v-for="one in list" :key="one.words" class="st-row" :class="{open: one.isOpen}"><span>{{ one.words }}</span>
      <small v-if="one.note">{{ one.note }}</small>
      <input type="text" :maxlength="LONGEST" :lang="tagOf(language.code)" dir="auto" :placeholder="one.usual || t('still in English')" :value="one.said" @input="say(one.words, $event.target.value)">
      <small v-if="one.lost.length">{{ t('"{0}" is missing here.', one.lost.join(' ')) }}</small></label></div>
  </PanelPart>
</template>
