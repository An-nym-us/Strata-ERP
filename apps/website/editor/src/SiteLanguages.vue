<script>
// The languages of the website: the one its pages are written in, and those they are translated to.
import { computed, ref } from 'vue'
import { PanelPart, StudioIcon, sure, t, useSide } from 'studio-kit'

import { LANGUAGES, languageNamed } from './languages.js'

export default {
  name: 'SiteLanguages',
  components: { PanelPart, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const site = useSide()
    const wanted = ref('')
    const there = computed(() => site.languages())
    const others = computed(() => LANGUAGES.filter((code) => !there.value.some((one) => one.code === code)).map((code) => [code, languageNamed(code)]))
    // The first one that is added says as well which one the pages are written in: until then nobody had to know.
    const first = ref((document.documentElement.lang || 'en').slice(0, 2))
    const add = () => {
      const now = there.value.length ? there.value : [{ code: first.value, name: languageNamed(first.value) }]
      if (!now.some((one) => one.code === wanted.value)) {
        site.setLanguages([...now, { code: wanted.value, name: languageNamed(wanted.value) }])
      }
      wanted.value = ''
    }
    const remove = async (language) => {
      if (await sure(t('Take {0} away? Its pages are gone for visitors. The translations stay, should you add it again.', language.name), t('Take it away'))) {
        const left = there.value.filter((one) => one.code !== language.code)
        site.setLanguages(left.length > 1 ? left : [])
      }
    }
    return { there, others, wanted, first, add, remove, t }
  },
}
</script>

<template>
  <PanelPart :title="t('Languages')" folded>
    <p class="st-hint">{{ there.length ? t('Visitors choose at the top of every page. You translate a page under "Page".') : t('Offer your pages in more than one language. You arrange a page once and translate its words.') }}</p>
    <p v-for="(language, at) in there" :key="language.code" class="ws-old"><span>{{ language.name }}<small v-if="!at" class="st-hint">{{ t('the pages are written in it') }}</small></span><button v-if="at" type="button" class="quiet st-button" :title="t('Take it away')" :aria-label="t('Take {0} away', language.name)" @click="remove(language)"><StudioIcon name="x" :size="14" /></button></p>
    <label v-if="!there.length" class="st-row"><span class="st-label">{{ t('Your pages are written in') }}</span><select v-model="first"><option v-for="[code, name] in others" :key="code" :value="code">{{ name }}</option></select></label>
    <label class="st-row"><span class="st-label">{{ t('Add a language') }}</span><select v-model="wanted" @change="wanted && add()"><option value="">{{ t('Choose') }}</option><option v-for="[code, name] in others" :key="code" :value="code" :disabled="!there.length && code === first">{{ name }}</option></select></label>
  </PanelPart>
</template>
