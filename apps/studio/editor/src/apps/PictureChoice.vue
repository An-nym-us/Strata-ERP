<script>
// Choosing the drawing of an app, found by a word of what the app is for; '' is the first letter of its name.
import { computed, ref } from 'vue'
import { t } from '@client/shared/texts.js'

import StudioIcon from '../kit/StudioIcon.vue'
import { finds } from '../kit/finding.js'
import AppPicture from './AppPicture.vue'
import { drawingWords } from './drawing-words.js'
import { pictureOf } from './drawings.js'

export default {
  name: 'PictureChoice',
  components: { AppPicture, StudioIcon },
  props: { modelValue: String, name: String },
  emits: ['update:modelValue'],

  setup(_props, { expose }) {
    expose({})
    const find = ref('')
    const all = Object.entries(drawingWords()).map(([key, words]) => ({ key, words, label: words.split(',')[0], icon: pictureOf(key) }))
    const listed = computed(() => all.filter((one) => finds(find.value, one.words)))
    return { find, listed, t }
  },
}
</script>

<template>
  <label class="st-find"><StudioIcon name="search" /><input v-model="find" type="text" :placeholder="t('Find a picture')"></label>
  <div class="st-pictures" role="group" :aria-label="t('Picture')">
    <button v-if="!find" type="button" :class="{on: !modelValue}" :aria-pressed="!modelValue" :aria-label="t('The first letter')" :title="t('The first letter')" @click="$emit('update:modelValue', '')"><AppPicture icon="" :name="name" /></button>
    <button v-for="one in listed" :key="one.key" type="button" :class="{on: one.key === modelValue}" :aria-pressed="one.key === modelValue" :aria-label="one.label" :title="one.label" @click="$emit('update:modelValue', one.key)"><AppPicture :icon="one.icon" :name="one.label" /></button>
  </div>
  <p v-if="!listed.length" class="st-hint">{{ t('No picture is called that.') }}</p>
</template>
