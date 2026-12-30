<script>
// The window to choose the picture `site.pictureFor` says, { owner, path }; it is there as long as that is said. A click on a picture
// takes it, as does one that was added once it is sent, and the window closes.
import { computed } from 'vue'
import { DialogBox, notify, t, useSide } from 'studio-kit'

import PictureChoice from './PictureChoice.vue'
import { GONE, pictureField } from './picture-drops.js'
import { readAt } from './typed-words.js'

export default {
  name: 'PictureWindow',
  components: { DialogBox, PictureChoice },

  setup(_props, { expose }) {
    expose({})
    const site = useSide()
    const { owner, path } = site.pictureFor
    const field = computed(() => pictureField(site, { owner, path }) || {})
    const chosen = computed(() => readAt(site.thingOf(owner), path) || '')
    const close = () => (site.pictureFor = null)
    const choose = (name) => {
      close()
      if (!site.givePicture(owner, path, name)) {
        notify(GONE)
      }
    }
    return { field, chosen, close, choose, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Choose a picture')" wide @close="close">
    <div class="ws-choosing"><PictureChoice shows-all :label="field.label" :hint="field.hint" :none="field.none" :only-added="field.onlyAdded" :model-value="chosen" @update:model-value="choose" /></div>
  </DialogBox>
</template>
