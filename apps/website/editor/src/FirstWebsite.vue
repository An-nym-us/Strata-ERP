<script>
// The way to a website by a few questions (SiteGuide.vue), in the window with the pages (PagePicker.vue): a large card before
// everything else where nobody has touched the website yet, and a quiet line at the end where there are pages already.
import { ref } from 'vue'
import { StudioIcon, t } from 'studio-kit'

import SiteGuide from './SiteGuide.vue'
import { LOOKS, pictureAddress } from './looks.js'
import './first-site.css'

export default {
  name: 'FirstWebsite',
  components: { SiteGuide, StudioIcon },
  props: { fresh: Boolean },
  emits: ['chosen'],

  setup(_props, { emit, expose }) {
    expose({})
    const asks = ref(false)
    const made = (page) => {
      asks.value = false
      emit('chosen', String(page))
    }
    const picture = pictureAddress(LOOKS[0].theme, 'fields')
    return { asks, made, picture, t }
  },
}
</script>

<template>
  <div v-if="fresh" class="ws-invite">
    <img :src="picture" alt="">
    <div><h3>{{ t('Make your website in four steps') }}</h3>
      <p>{{ t('You answer a few questions and see it grow beside them. Nobody else sees it before you publish it.') }}</p>
      <button type="button" class="btn primary" @click="asks = true">{{ t('Begin') }}</button></div>
  </div>
  <p v-else class="ws-invite-later"><button type="button" class="st-button" @click="asks = true"><StudioIcon name="question" />{{ t('Set up with a few questions') }}</button></p>
  <SiteGuide v-if="asks" :fresh="fresh" @close="asks = false" @made="made" />
</template>
