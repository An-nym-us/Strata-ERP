<script>
// A new page: what it is called, what it begins with, and whether the menu leads to it. Its address is made from its name.
import { computed, reactive, ref, watch } from 'vue'
import { PanelPick, PanelSwitch, PanelText, StudioIcon, api, attempt, submitForm, sure, t, useSide } from 'studio-kit'

import { WHERE_KEEPING_IS_SET } from './legal-pages.js'
import { MOST_ENTRIES } from './menu-lines.js'
import { TEMPLATES } from './ready.js'
import { readKeeping } from './site-pages.js'

const EMPTY = 'empty' // the first of the ready ones
const FOR_THE_LAW = ['privacy', 'imprint', 'terms'] // ready ones the footer usually leads to, which somebody has to read who knows the law

export default {
  name: 'NewPage',
  components: { PanelPick, PanelSwitch, PanelText, StudioIcon },
  emits: ['chosen'],

  setup(_props, { emit, expose }) {
    expose({})
    const site = useSide()
    const name = ref('')
    const beginning = ref(EMPTY) // what a new page begins with: the key of a ready one, or "own:7", a template people kept
    const own = computed(() => site.templates.find((one) => `own:${one.id}` === beginning.value))
    const isForTheLaw = computed(() => FOR_THE_LAW.includes(beginning.value))
    const isPrivacy = computed(() => beginning.value === 'privacy')
    const wantsMenu = ref(true)
    const isFull = computed(() => site.isMenuFull())
    const inMenu = computed({ get: () => wantsMenu.value && !isFull.value, set: (on) => (wantsMenu.value = on) })
    watch(isForTheLaw, (is) => (wantsMenu.value = !is), { flush: 'sync' })
    const contentOf = async () => {
      if (!own.value) {
        const { make: contentWith } = TEMPLATES.find(({ key }) => key === beginning.value)
        return contentWith(isPrivacy.value ? { keeps: await readKeeping() } : {})
      }
      const [kept] = (await api.model('website.template', 'read', { ids: [own.value.id], fields: ['content'] })).records
      return kept.content
    }
    // The content comes first: a page that cannot begin with it is not made.
    const makePage = async () => {
      const content = await contentOf()
      const { id } = await site.makePage({ name: name.value.trim(), content, inMenu: inMenu.value })
      emit('chosen', String(id))
    }
    // Asked for twice at once it is made once.
    const making = reactive({ busy: false, problem: '' })
    const make = async () => {
      if (name.value.trim()) {
        await submitForm(making, () => attempt(makePage))
      }
    }
    const beginWith = (which) => {
      beginning.value = which
      if (isForTheLaw.value && !name.value.trim()) {
        name.value = TEMPLATES.find(({ key }) => key === which).label
      }
    }
    const forget = async () => {
      const template = own.value
      if (await sure(t('Delete the template "{0}"? The pages that began with it stay as they are.', template.name), t('Delete'), true)) {
        await attempt(async () => {
          await site.forgetTemplate(template)
          beginWith(EMPTY)
        })
      }
    }
    // One's own stand behind "Empty", before the ready ones.
    const beginnings = computed(() => {
      const [empty, ...ready] = TEMPLATES.map(({ key, label }) => [key, label])
      return [empty, ...site.templates.map((one) => [`own:${one.id}`, t('Yours: {0}', one.name)]), ...ready]
    })
    return { MOST_ENTRIES, name, beginning, beginnings, beginWith, own, isForTheLaw, isPrivacy, WHERE_KEEPING_IS_SET, isFull, inMenu, making, make, forget, t }
  },
}
</script>

<template>
  <form class="ws-new" @submit.prevent="make"><PanelText v-model="name" :label="t('Or make a new page')" :placeholder="t('What it is called')" />
    <PanelPick listed :label="t('It begins with')" :choices="beginnings" :model-value="beginning" @update:model-value="beginWith" />
    <fieldset class="ws-new-menu" :disabled="isFull"><PanelSwitch v-model="inMenu" :label="t('Put it in the menu')" :hint="isFull ? t('The menu is full: it holds {0} entries.', MOST_ENTRIES) : ''" /></fieldset>
    <p v-if="isForTheLaw" class="st-hint">{{ t('Have somebody who knows the law read it before you publish. What has to stand there differs from country to country.') }}</p>
    <p v-if="isPrivacy" class="st-hint">{{ WHERE_KEEPING_IS_SET }}</p>
    <button v-if="own" type="button" class="quiet st-button" @click="forget"><StudioIcon name="trash" :size="14" />{{ t('Delete this template') }}</button>
    <button type="submit" class="btn primary" :disabled="making.busy || !name.trim()">{{ t('Make it') }}</button></form>
</template>
