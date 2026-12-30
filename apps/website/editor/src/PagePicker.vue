<script>
// Choosing a page of the website, or making a new one.
import { onMounted, reactive, ref } from 'vue'
import { PanelPick, PanelText, StudioIcon, api, attempt, submitForm, t, useSide } from 'studio-kit'

import { TEMPLATES } from './ready.js'

export default {
  name: 'PagePicker',
  components: { PanelPick, PanelText, StudioIcon },
  emits: ['chosen'],

  setup(_props, { emit, expose }) {
    expose({})
    const site = useSide()
    const name = ref('')
    const template = ref(0)
    // The first part of addresses that belong to other languages, of those that are published and those that are drafted.
    const languages = ref([])
    const readLanguages = async () => {
      const [website] = (await api.model('website', 'search', { domain: [], fields: ['content'], order: 'id', limit: 1 })).records
      const published = (website && website.content.languages) || []
      return [published, site.draft.ready ? site.languages() : []].flatMap((known) => known.slice(1)).map(({ code }) => code)
    }
    onMounted(() =>
      attempt(async () => {
        await site.readPages()
        languages.value = await readLanguages()
      }),
    )
    // "Our bikes" is found at /site/our-bikes, a second page of that name at /site/our-bikes-2; /site/assets is the website's own. Of a name without any letter an
    // address can hold the server makes one.
    const pathOf = (words) => {
      const path = words
        .normalize('NFD')
        .toLowerCase()
        .replace(/[\u0300-\u036f]/gu, '')
        .replace(/[^a-z0-9]+/gu, '-')
        .replace(/^-|-$/gu, '')
      const isTaken = (one) => ['assets', ...languages.value].includes(one) || site.pages.some((page) => page.path === one)
      const numbered = (number) => (number > 1 ? `${path}-${number}` : path)
      let number = 1
      while (isTaken(numbered(number))) {
        number += 1
      }
      return path ? { path: numbered(number) } : {}
    }
    // What a new page begins with is its draft: nobody sees it before it is published. Asked for twice at once it is made once.
    const making = reactive({ busy: false, problem: '' })
    const makePage = async () => {
      const { id } = await api.model('website.page', 'create', { values: { name: name.value.trim(), ...pathOf(name.value) } })
      await api.call('website.page.version', [], 'keep_draft', [id, JSON.stringify(TEMPLATES[template.value].make()), 0, ''])
      emit('chosen', String(id))
    }
    const make = () => submitForm(making, () => attempt(makePage))
    const BEGINNINGS = TEMPLATES.map(({ label }, at) => [at, label])
    return { site, name, template, making, make, BEGINNINGS, t }
  },
}
</script>

<template>
  <div class="st-picker"><section>
                           <button v-for="page in site.pages" :key="page.id" type="button" class="st-choice" @click="$emit('chosen', String(page.id))"><StudioIcon name="site" /><span>{{ page.name }}<small class="st-hint">{{ [page.path ? '' : t('front page'), page.is_published ? '' : t('nobody sees it yet')].filter(Boolean).join(' · ') }}</small></span></button>
                         </section>
    <form class="ws-new" @submit.prevent="make"><PanelText v-model="name" :label="t('Or make a new page')" :placeholder="t('What it is called')" />
      <PanelPick listed :label="t('It begins with')" :choices="BEGINNINGS" :model-value="template" @update:model-value="template = Number($event)" />
      <button type="submit" class="btn primary" :disabled="making.busy || !name.trim()">{{ t('Make it') }}</button></form></div>
</template>
