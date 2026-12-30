<script>
// Choosing a picture: one of the website's own drawings, shown in its colours, or one people added; and adding one, chosen
// from the computer or dropped here.
import { computed, ref } from 'vue'
import { FileThumb, StudioIcon, api, attempt, inTurn, notify, sure, t, useAdding, useDropping, useSide } from 'studio-kit'

import { pictureAddress } from './looks.js'
import { keepPicture, nameOf, sized } from './pictures.js'

const MANY = 8 // more are searched

export default {
  name: 'PictureChoice',
  components: { FileThumb, StudioIcon },
  props: { label: String, modelValue: String, none: Boolean, onlyAdded: Boolean },
  emits: ['update:modelValue'],

  setup(_props, { emit, expose }) {
    expose({})
    const site = useSide()
    const input = ref(null)
    const wanted = ref('')
    const readying = ref(false)
    if (!site.own.length) {
      attempt(site.readOwn)
    }
    const adding = useAdding(async (sent) => {
      const made = await keepPicture(sent)
      site.own = [made, ...site.own]
      emit('update:modelValue', nameOf(made))
    })
    const add = (files) =>
      attempt(async () => {
        const pictures = [...files].filter((file) => file.type.startsWith('image/'))
        if (!pictures.length) {
          notify(t('Choose a picture: a PNG, JPEG, WebP or GIF file'))
        }
        readying.value = true
        try {
          // One after the other: they are shown in the order they were chosen, and a large one takes much memory while it is read.
          await inTurn(pictures, async (picture) => adding.add([await sized(picture)]))
        } finally {
          readying.value = false
        }
      })
    const chosen = (event) => {
      add(event.target.files)
      event.target.value = ''
    }
    const forget = (picture) =>
      attempt(async () => {
        if (await sure(t('Delete the picture "{0}"? It is gone for good, also from older versions of your pages.', picture.name), t('Delete'), true)) {
          await api.model('website.picture', 'unlink', { ids: [picture.id] })
          site.own = site.own.filter((one) => one.id !== picture.id)
        }
      })
    const dropping = useDropping(add)
    const found = computed(() => site.own.filter((one) => one.name.toLowerCase().includes(wanted.value.trim().toLowerCase())))
    return { adding, chosen, drag: dropping.drag, dropping, forget, found, input, MANY, nameOf, pictureAddress, readying, site, t, wanted }
  },
}
</script>

<template>
  <div class="st-row ws-pictures" :class="{over: drag.over}" @dragenter="dropping.enter" @dragover="dropping.enter" @dragleave="dropping.leave" @drop="dropping.let"><span class="st-label">{{ label }}</span>
    <button type="button" class="st-button ws-add-picture" @click="input.click()"><StudioIcon name="picture" />{{ readying ? t('One moment…') : t('Add your own') }}</button>
    <input ref="input" type="file" accept="image/png,image/jpeg,image/webp,image/gif" multiple hidden @change="chosen">
    <p v-for="job in adding.jobs" :key="job.key" class="st-hint ws-sending"><span>{{ job.problem || job.name }}</span><progress v-if="!job.problem" :max="job.size" :value="job.sent" /><button type="button" class="quiet st-button" @click="job.problem ? adding.again(job) : adding.drop(job)">{{ job.problem ? t('Try again') : t('Stop') }}</button></p>
    <input v-if="site.own.length > MANY" v-model="wanted" class="st-find ws-find" type="search" :placeholder="t('Find a picture')" :aria-label="t('Find a picture')">
    <div class="ws-arts" role="group" :aria-label="label">
      <span v-for="picture in found" :key="picture.id" class="ws-own"><button type="button" :class="{on: modelValue === nameOf(picture)}" :aria-pressed="modelValue === nameOf(picture)" :title="picture.name" @click="$emit('update:modelValue', nameOf(picture))"><FileThumb :file="picture.picture" /></button><button type="button" class="ws-forget" :title="t('Delete this picture')" :aria-label="t('Delete the picture {0}', picture.name)" @click="forget(picture)"><StudioIcon name="x" :size="12" /></button></span>
      <button v-for="name in onlyAdded ? [] : site.kit.pictures" v-show="!wanted" :key="name" type="button" :class="{on: modelValue === name}" :aria-pressed="modelValue === name" :title="name" @click="$emit('update:modelValue', name)"><img :src="pictureAddress(site.theme(), name)" :alt="name" loading="lazy"></button>
      <button v-if="none" type="button" :class="{on: !modelValue}" :aria-pressed="!modelValue" @click="$emit('update:modelValue', '')">{{ t('None') }}</button></div></div>
</template>
