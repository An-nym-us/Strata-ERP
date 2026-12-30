<script>
// Choosing a picture: one of the website's own drawings, shown in its colours and found by what is on it, or one people added;
// adding one, chosen from the computer or dropped here; and cutting the one that is chosen (CutPicture.vue).
import { computed, ref, watch } from 'vue'
import { StudioIcon, attempt, inTurn, t, useDropping, useSide } from 'studio-kit'

import CutPicture from './CutPicture.vue'
import OwnPicture from './OwnPicture.vue'
import SendingLines from './SendingLines.vue'
import { pictureAddress } from './looks.js'
import { addPicture, addingPictures, canCut, forgetPicture, isUnknown, nameOf, picturesAmong } from './pictures.js'
import { drawingWords, finderOf, firstWord } from './search-words.js'

const MANY = 8 // so many are searched, and of the added ones more are shown when somebody asks for all

export default {
  name: 'PictureChoice',
  components: { CutPicture, OwnPicture, SendingLines, StudioIcon },
  props: { label: String, modelValue: String, none: Boolean, onlyAdded: Boolean, showsAll: Boolean, hint: { type: String, default: '' } },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const site = useSide()
    const input = ref(null)
    const wanted = ref('')
    const readying = ref(false)
    const read = () => attempt(site.readOwn)
    watch(
      () => props.modelValue,
      (name) => (!site.own.length || isUnknown(site.own, name)) && read(),
      { immediate: true },
    )
    const adding = addingPictures(site, (name) => emit('update:modelValue', name))
    const add = (files) =>
      attempt(async () => {
        const pictures = picturesAmong(files)
        readying.value = true
        try {
          // One after the other: they are shown in the order they were chosen, and a large one takes much memory while it is read.
          await inTurn(pictures, (picture) => addPicture(adding, picture))
        } finally {
          readying.value = false
        }
      })
    const chosen = (event) => {
      add(event.target.files)
      event.target.value = ''
    }
    const forget = (picture) => forgetPicture(site, picture)
    const dropping = useDropping(add)
    const isChosen = (picture) => nameOf(picture) === props.modelValue
    const words = drawingWords()
    const titleOf = (name) => firstWord(words, name)
    const wordsOf = (name) => [words[name] || name]
    const drawings = computed(() => {
      const names = props.onlyAdded ? [] : site.kit.pictures
      const fitsOurs = finderOf(wanted.value, names.map(wordsOf))
      return names.filter((name) => fitsOurs(...wordsOf(name)))
    })
    const fits = computed(() => finderOf(wanted.value, site.own.map((one) => [one.name])))
    // A part of a picture is found where its original is cut; here only the one that is chosen stands beside it.
    const found = computed(() => site.own.filter((one) => (!one.original_id || isChosen(one)) && fits.value(one.name)))
    const isMany = computed(() => site.own.length + (props.onlyAdded ? 0 : site.kit.pictures.length) >= MANY)
    const all = ref(false)
    const shown = computed(() => (all.value || props.showsAll || wanted.value.trim() ? found.value : found.value.filter((one, at) => at < MANY || isChosen(one))))
    const toCut = computed(() => site.own.find((one) => isChosen(one) && canCut(one)))
    const cutting = ref(null) // the picture the window is open for
    return { adding, all, chosen, cutting, drag: dropping.drag, drawings, dropping, forget, found, input, isChosen, isMany, MANY, nameOf, pictureAddress, readying, shown, site, t, titleOf, toCut, wanted }
  },
}
</script>

<template>
  <div class="st-row ws-pictures" :class="{over: drag.over}" @dragenter="dropping.enter" @dragover="dropping.enter" @dragleave="dropping.leave" @drop="dropping.let"><span class="st-label">{{ label }}</span>
    <div class="ws-add-picture ws-buttons"><button type="button" class="st-button" @click="input.click()"><StudioIcon name="picture" />{{ readying ? t('One moment…') : t('Add your own') }}</button>
      <button v-if="toCut" type="button" class="st-button" aria-haspopup="dialog" :title="t('Cut or turn the picture that is chosen')" @click="cutting = toCut"><StudioIcon name="crop" />{{ t('Cut or turn') }}</button></div>
    <input ref="input" type="file" accept="image/png,image/jpeg,image/webp,image/gif" multiple hidden @change="chosen">
    <SendingLines :adding="adding" />
    <input v-if="isMany" v-model="wanted" class="st-find ws-find" type="search" :placeholder="t('Find a picture')" :aria-label="t('Find a picture')">
    <div class="ws-arts" role="group" :aria-label="label">
      <OwnPicture v-for="picture in shown" :key="picture.id" :picture="picture" :chosen="isChosen(picture)" @choose="$emit('update:modelValue', nameOf(picture))" @forget="forget(picture)" />
      <button v-if="!showsAll && !wanted.trim() && found.length > MANY" type="button" @click="all = !all">{{ all ? t('Fewer') : t('All {0}', found.length) }}</button>
      <button v-for="name in drawings" :key="name" type="button" :class="{on: modelValue === name}" :aria-pressed="modelValue === name" :title="titleOf(name)" @click="$emit('update:modelValue', name)"><img :src="pictureAddress(site.theme(), name)" :alt="titleOf(name)" loading="lazy"></button>
      <button v-if="none" type="button" :class="{on: !modelValue}" :aria-pressed="!modelValue" @click="$emit('update:modelValue', '')">{{ t('None') }}</button></div>
    <small v-if="wanted.trim() && !shown.length && !drawings.length" role="status">{{ t('No picture is called that.') }}</small>
    <small v-if="hint">{{ hint }}</small>
    <CutPicture v-if="cutting" :picture="cutting" @chosen="$emit('update:modelValue', $event)" @close="cutting = null" /></div>
</template>
