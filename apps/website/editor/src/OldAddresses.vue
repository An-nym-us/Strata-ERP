<script>
// Old addresses that lead on to pages of the website, folded away under "Advanced": they are kept by themselves, and can be forgotten.
import { computed, ref, watch } from 'vue'
import { PanelPart, StudioIcon, attempt, finds, t, useSide } from 'studio-kit'

import { newestAnswer } from './answers.js'
import { readOld, written } from './site-pages.js'

const MANY = 6 // from so many on there is a box to search them

export default {
  name: 'OldAddresses',
  components: { PanelPart, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const site = useSide()
    const all = ref([])
    const asked = ref('')
    const newest = newestAnswer()
    const read = () => attempt(() => newest(readOld(), (olds) => (all.value = olds)))
    // Each with the page it leads to. One whose page is not in the list any more goes with the next answer.
    const led = computed(() => all.value.map((old) => ({ ...old, address: written(old.path), page: site.pages.find(({ id }) => id === old.page_id) })).filter(({ page }) => page))
    const shown = computed(() => led.value.filter(({ address, page }) => led.value.length < MANY || finds(asked.value, address, page.name)))
    // The window reads the list of pages when it opens, and anew after whatever is done to one, which may make old addresses or end them.
    watch(() => site.pages, read)
    const forget = (old) => attempt(async () => (await site.forgetOld(old)) && read())
    return { asked, led, shown, forget, MANY, t }
  },
}
</script>

<template>
  <PanelPart v-if="led.length" folded :title="t('Advanced')" :note="t('Old addresses that lead on ({0})', led.length)">
    <span class="st-label">{{ t('Old addresses that lead on ({0})', led.length) }}</span>
    <label v-if="led.length >= MANY" class="st-find"><StudioIcon name="search" /><input type="search" :value="asked" :placeholder="t('Find an address')" :aria-label="t('Find an address')" @input="asked = $event.target.value"></label>
    <div v-for="old in shown" :key="old.id" class="ws-old"><span><bdi dir="ltr">{{ old.address }}</bdi> {{ t('leads to "{0}"', old.page.name) }}<small v-if="!old.page.is_published" class="st-hint">{{ t('Nobody sees "{0}", so visitors find nothing there.', old.page.name) }}</small></span>
      <button type="button" class="quiet st-button" :title="t('Forget it')" :aria-label="t('Forget the address {0}', old.address)" @click="forget(old)"><StudioIcon name="x" :size="14" /></button></div>
    <p v-if="!shown.length" class="st-hint">{{ t('Nothing is called that.') }}</p>
    <p class="st-hint">{{ t('An old address is kept by itself when you change the address of a page that was published.') }}</p>
  </PanelPart>
</template>
