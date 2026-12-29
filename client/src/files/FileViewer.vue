<script>
// Looks at files over the screen, one at a time, with the others of the same place a key or a press
// away. Pictures, PDFs, text, sound and video are shown; anything else can only be downloaded.
import { computed, onBeforeUnmount, onMounted, ref, watch } from 'vue'

import { addressOf, sizeText, sortOf } from './files.js'
import { device } from '../shared/device.js'
import { openSheet } from '../shared/sheets.js'
import { state } from '../shared/store.js'
import { t } from '../shared/texts.js'
import FileThumb from './FileThumb.vue'

const MOST_TEXT = 512 * 1024 // bytes of a text that are read for showing it

export default {
  name: 'FileViewer',
  components: { FileThumb },

  setup(_props, { expose }) {
    expose({})
    const files = computed(() => (state.viewing ? state.viewing.files : []))
    const file = computed(() => (state.viewing ? files.value[state.viewing.at] : null))
    // review: the PDF's frame has no sandbox: that the server sends it only as that kind, with headers that keep it from running anything
    const sort = computed(() => sortOf(file.value))
    const large = ref(false) // a picture in its own size, not fitted to the screen
    const way = ref('view-next') // which way the next one comes in
    const text = ref('')
    const root = ref(null)
    const before = document.activeElement
    const close = () => (state.viewing = null)
    const go = (by) => {
      const at = state.viewing.at + by
      if (at >= 0 && at < files.value.length) {
        way.value = by > 0 ? 'view-next' : 'view-before'
        state.viewing.at = at
      }
    }
    const keys = (event) => {
      const does = { Escape: close, ArrowLeft: () => go(-1), ArrowRight: () => go(1) }[event.key]
      if (does) {
        event.preventDefault()
        event.stopPropagation()
        does()
      }
    }
    watch(
      file,
      async (one) => {
        large.value = false
        text.value = ''
        if (one && sortOf(one) === 'text') {
          const {viewing} = state
          const answer = await fetch(addressOf(one), { headers: { Range: `bytes=0-${MOST_TEXT - 1}` } }).catch(() => null)
          const words = answer && answer.ok ? await answer.text() : t('This file cannot be shown.')
          if (state.viewing === viewing && one === file.value) {
            text.value = words
          }
        }
      },
      { immediate: true },
    )
    let release = null // a phone's Back closes it, and not the page under it
    onMounted(() => {
      root.value.focus()
      release = device.phone && openSheet(close)
    })
    onBeforeUnmount(() => {
      if (release) {
        release()
      }
      if (before && before.focus) {
        before.focus()
      }
    })
    return { state, files, file, sort, large, way, text, root, close, go, keys, addressOf, sizeText, t }
  },
}
</script>

<template>
  <teleport to="body">
    <section ref="root" class="viewer" role="dialog" aria-modal="true" :aria-label="file.name" tabindex="-1" @keydown="keys">
      <header class="viewer-head">
        <span class="viewer-name">{{ file.name }}</span><span class="viewer-size">{{ sizeText(file.size) }}</span><span v-if="files.length > 1" class="viewer-size">{{ t('{0} of {1}', state.viewing.at + 1, files.length) }}</span>
        <span class="grow" />
        <a class="btn" :href="addressOf(file, 'content')" :download="file.name">{{ t('Download') }}</a>
        <button class="btn" type="button" :aria-label="t('Close')" @click="close">×</button>
      </header>
      <transition :name="way" mode="out-in">
        <div :key="file.id" class="viewer-ground" @click.self="close">
          <img v-if="sort === 'picture'" class="viewer-picture" :class="{large}" :src="addressOf(file)" :alt="file.name" @click="large = !large">
          <video v-else-if="sort === 'video'" class="viewer-picture" :src="addressOf(file)" controls />
          <audio v-else-if="sort === 'sound'" :src="addressOf(file)" controls />
          <iframe v-else-if="sort === 'pdf'" class="viewer-page" :src="addressOf(file)" :title="file.name" />
          <pre v-else-if="sort === 'text'" class="viewer-page viewer-text">{{ text }}</pre>
          <div v-else class="viewer-none"><FileThumb :file="file" /><p>{{ t('This kind of file is not shown here. Download it to open it.') }}</p></div>
        </div>
      </transition>
      <button v-if="state.viewing.at > 0" class="before viewer-go" type="button" :aria-label="t('The one before')" @click="go(-1)">‹</button>
      <button v-if="state.viewing.at < files.length - 1" class="next viewer-go" type="button" :aria-label="t('The next one')" @click="go(1)">›</button>
    </section>
  </teleport>
</template>
