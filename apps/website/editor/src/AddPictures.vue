<script>
// Adds pictures to the picked wall or to its like: as many at once as somebody chooses, or drops on the list this stands in (LineList.vue,
// which gives them to `add`). They come one after the other (bringPictures in picture-drops.js), also when something else is picked by
// then; how far they are is shown here and at their place on the page.
import { computed, ref } from 'vue'
import { StudioIcon, t, useSide } from 'studio-kit'

import SendingLines from './SendingLines.vue'
import './add-pictures.css'

export default {
  name: 'AddPictures',
  components: { SendingLines, StudioIcon },

  setup(_props, { expose }) {
    const site = useSide()
    const input = ref(null)
    const owner = computed(() => ({ item: site.picked?.item }))
    const room = computed(() => site.roomFor(owner.value))
    const adding = computed(() => site.severalFor({ owner: owner.value })?.adding)
    const add = (files) => site.bringPictures([...files], { owner: owner.value })
    const chosen = (event) => {
      add(event.target.files)
      event.target.value = '' // so that the same ones can be chosen once more
    }
    expose({ add })
    return { input, room, adding, add, chosen, t }
  },
}
</script>

<template>
  <div class="ws-add-pictures">
    <button type="button" class="st-button" :disabled="!room" @click="input.click()"><StudioIcon name="picture" />{{ t('Add pictures') }}</button>
    <input ref="input" type="file" accept="image/png,image/jpeg,image/webp,image/gif" multiple hidden @change="chosen">
    <template v-if="adding"><SendingLines :adding="adding" />
      <p v-if="adding.waiting.length || !adding.jobs.length" class="st-hint ws-sending" role="status"><span>{{ adding.waiting.length ? t('One moment… Still to come: {0}', adding.waiting.length) : t('One moment…') }}</span><button v-if="adding.waiting.length" type="button" class="quiet st-button" @click="adding.leaveOut()">{{ t('Leave them out') }}</button></p></template>
    <small v-else>{{ room ? t('You can choose several at once, or drop them here.') : t('There is no room for more pictures here.') }}</small>
  </div>
</template>
