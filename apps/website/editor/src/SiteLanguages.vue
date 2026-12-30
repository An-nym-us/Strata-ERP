<script>
// The languages of the website: the one its pages are written in, those they are translated to, whether a visitor is met in
// the one of their browser, and the small words it says itself in the first of them.
import { computed } from 'vue'
import { PanelPart, PanelSwitch, StudioIcon, sure, t, useSide } from 'studio-kit'

import OwnWords from './OwnWords.vue'
import { LANGUAGES, languageNamed } from './languages.js'

export default {
  name: 'SiteLanguages',
  components: { OwnWords, PanelPart, PanelSwitch, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const site = useSide()
    const there = computed(() => site.languages())
    const ALL = LANGUAGES.map((code) => [code, languageNamed(code)])
    const others = computed(() => ALL.filter(([code]) => !there.value.some((one) => one.code === code)))
    const named = (code) => ({ code, name: languageNamed(code) })
    // The one the pages are written in is kept when it is the only one, too: browsers are told, and the small words go by it.
    const writeIn = (code) => site.setLanguages([named(code)])
    const add = (box) => {
      site.setLanguages([...there.value, named(box.value)])
      box.value = '' // it offers the next one
    }
    const remove = async (language) => {
      if (await sure(t('Take {0} away? Its pages are gone for visitors. The translations stay, should you add it again.', language.name), t('Take it away'))) {
        site.setLanguages(there.value.filter((one) => one.code !== language.code))
      }
    }
    return { site, there, others, writeIn, add, remove, ALL, t }
  },
}
</script>

<template>
  <PanelPart :title="t('Languages')" folded>
    <p class="st-hint">{{ there.length > 1 ? t('Visitors choose at the top of every page. You translate a page under "Page".') : t('Offer your pages in more than one language. You arrange a page once and translate its words.') }}</p>
    <label v-if="there.length < 2" class="st-row"><span class="st-label">{{ t('Your pages are written in') }}</span><select :value="there.length ? there[0].code : ''" @change="writeIn($event.target.value)"><option value="" disabled>{{ t('Choose') }}</option><option v-for="[code, name] in ALL" :key="code" :value="code">{{ name }}</option></select>
      <small>{{ t('Browsers, search engines and the small words of the website go by it.') }}</small></label>
    <template v-else><p v-for="(language, at) in there" :key="language.code" class="ws-old"><span>{{ language.name }}<small v-if="!at" class="st-hint">{{ t('the pages are written in it') }}</small></span><button v-if="at" type="button" class="quiet st-button" :title="t('Take it away')" :aria-label="t('Take {0} away', language.name)" @click="remove(language)"><StudioIcon name="x" :size="14" /></button></p></template>
    <label v-if="there.length" class="st-row"><span class="st-label">{{ t('Add a language') }}</span><select value="" @change="add($event.target)"><option value="" disabled>{{ t('Choose') }}</option><option v-for="[code, name] in others" :key="code" :value="code">{{ name }}</option></select></label>
    <PanelSwitch v-if="there.length > 1" :label="t('Greet visitors in the language of their browser')" :hint="t('On their first visit, where the page is translated. They can always choose another at the top.')" :model-value="site.welcomes()" @update:model-value="site.setWelcomes" />
  </PanelPart>
  <OwnWords v-if="there.length" :key="there[0].code" :language="there[0]" />
</template>
