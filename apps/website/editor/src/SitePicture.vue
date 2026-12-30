<script>
// The website as it grows beside the questions (SiteGuide.vue): one of its pages as the server draws it, a computer's screen wide and
// made smaller to fit. It is only looked at: nothing in it runs, is clicked or reached by keyboard, and the questions never wait for it.
import { computed, onBeforeUnmount, onMounted, ref, watch } from 'vue'
import { PanelPick, ask, t } from 'studio-kit'

import { newestAnswer } from './answers.js'

const WIDTH = 1200 // pixels the page is drawn wide, as .ws-site-page in first-site.css has it
const LATER = 400 // milliseconds after the last change

// What is asked for, without the ids: they are new each time the pages are put together, and nothing of them is seen.
const seenOf = (asked) => JSON.stringify(asked, (key, value) => (key === 'id' ? undefined : value))

export default {
  name: 'SitePicture',
  components: { PanelPick },
  // `pages`: [{ key, name, content }]. `shared`: what every page shares. `chooses`: which page is shown can be chosen.
  props: { pages: Array, shared: Object, chooses: Boolean },

  setup(props, { expose }) {
    expose({})
    const wanted = ref('')
    const page = computed(() => props.pages.find(({ key }) => key === wanted.value) || props.pages[0])
    const failed = ref(false)
    // What was drawn, [{ nth, html }], the newest last. The one before stays in sight until the newest has all its looks and pictures.
    const drawings = ref([])
    const newest = newestAnswer()
    let nth = 0
    const take = ({ html }) => {
      nth += 1
      failed.value = false
      drawings.value = [...drawings.value.slice(0, 1), { nth, html }]
    }
    const asked = computed(() => page.value && { page: 0, name: page.value.name, content: page.value.content, site: props.shared })
    let drawnOf = ''
    async function draw() {
      const seen = seenOf(asked.value)
      if (!asked.value || seen === drawnOf) {
        return
      }
      drawnOf = seen
      try {
        await newest(ask('/api/website/draw', asked.value), take)
      } catch {
        if (drawnOf === seen) {
          failed.value = true
          drawnOf = '' // asked for again with the next change, also where it goes back to this
        }
      }
    }
    let waiting = 0
    watch(asked, () => {
      clearTimeout(waiting)
      waiting = setTimeout(draw, LATER)
    })

    const box = ref(null)
    const scale = ref(0)
    const height = ref(0)
    let watching = null
    onMounted(() => {
      draw()
      watching = new ResizeObserver(() => (scale.value = box.value.clientWidth / WIDTH))
      watching.observe(box.value)
    })
    onBeforeUnmount(() => {
      clearTimeout(waiting)
      watching.disconnect()
    })
    const loaded = (drawing, event) => {
      height.value = event.target.contentDocument.documentElement.offsetHeight
      drawings.value = drawings.value.filter((one) => one.nth >= drawing.nth)
    }
    const choices = computed(() => props.pages.map(({ key, name }) => [key, name]))
    return { box, choices, drawings, failed, height, loaded, page, scale, wanted, t }
  },
}
</script>

<template>
  <div class="ws-site">
    <PanelPick v-if="chooses && page" listed :label="t('Look at')" :choices="choices" :model-value="page.key" @update:model-value="wanted = $event" />
    <div ref="box" class="ws-site-box" aria-hidden="true">
      <div class="ws-site-whole" :style="{height: `${height * scale}px`}">
        <!-- review: as in PageCanvas.vue, only the sandbox keeps a drawn page from running -->
        <iframe v-for="(drawing, at) in drawings" :key="drawing.nth" class="ws-site-page" :class="{coming: at > 0}" sandbox="allow-same-origin" scrolling="no" tabindex="-1" inert :srcdoc="drawing.html" :title="t('How it looks')" :style="{height: `${height || 800}px`, transform: `scale(${scale})`}" @load="loaded(drawing, $event)" />
      </div>
    </div>
    <p v-if="failed" class="st-hint" role="status">{{ t('The picture cannot be drawn now. You can go on.') }}</p>
  </div>
</template>
