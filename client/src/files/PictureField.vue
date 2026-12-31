<script>
// A picture of a record: a tile that shows it, to look at large, change (choose one, drop one, take
// one with the camera) or take off. Without one, a drawing says what goes there.
import { computed, inject, onBeforeUnmount, onMounted, ref } from 'vue'

import { addressOf, hasCamera, look, useAdding, useDropping } from './files.js'
import { copyFor } from './picture-size.js'
import { notify } from '../shared/store.js'
import { t } from '../shared/texts.js'
import CameraBox from './CameraBox.vue'

export default {
  name: 'PictureField',
  components: { CameraBox },
  // size: how large the view wants it (picture-size.js)
  props: { modelValue: Object, readonly: Boolean, round: Boolean, size: Object, label: String },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const form = inject('form', null)
    const file = computed(() => (props.modelValue && props.modelValue.id ? props.modelValue : null))
    const taking = ref(false)
    const input = ref(null)
    const adding = useAdding((made) => emit('update:modelValue', made))
    const job = computed(() => adding.jobs[adding.jobs.length - 1] || null)
    const add = (files) => {
      const picture = [...files].find((one) => one.type.startsWith('image/'))
      if (props.readonly) {
        return
      }
      if (!picture) {
        notify(t('Choose a picture: a PNG, JPEG, WebP or GIF file'))
        return
      }
      [...adding.jobs].forEach(adding.drop)
      adding.add([picture])
    }
    const choose = (event) => {
      add(event.target.files)
      event.target.value = ''
    }
    const taken = (picture) => {
      taking.value = false
      add([picture])
    }
    const dropping = useDropping(add)
    const waits = form && form.waits
    onMounted(() => waits && waits.add(adding.settled))
    onBeforeUnmount(() => waits && waits.delete(adding.settled))
    return { file, job, input, taking, choose, taken, dropping, drag: dropping.drag, addressOf, copyFor, look, hasCamera, dropJob: adding.drop, t }
  },
}
</script>

<template>
  <div class="picture" :class="{round, over: drag.over && !readonly, none: !file, sized: size}" :style="size" @dragenter="dropping.enter" @dragover="dropping.enter" @dragleave="dropping.leave" @drop="dropping.let">
    <transition name="fade" mode="out-in">
      <button v-if="file" :key="file.id" class="picture-look" type="button" :aria-label="t('Look at {0}', file.name)" @click="look([file])"><img :src="addressOf(file, copyFor(size))" :alt="label || file.name" draggable="false"></button>
      <button v-else key="none" class="picture-look" type="button" :disabled="readonly" :aria-label="t('Add a picture')" @click="input.click()">
        <svg viewBox="0 0 48 48" aria-hidden="true"><path class="lens" d="M8 15h7l3-5h12l3 5h7a3 3 0 0 1 3 3v18a3 3 0 0 1-3 3H8a3 3 0 0 1-3-3V18a3 3 0 0 1 3-3z" /><circle class="lens" cx="24" cy="26" r="7.5" /></svg>
      </button>
    </transition>
    <svg v-if="job" class="ring" viewBox="0 0 36 36" aria-hidden="true"><circle cx="18" cy="18" r="15" /><circle class="done" cx="18" cy="18" r="15" pathLength="100" :style="{strokeDashoffset: 100 - 100 * job.sent / Math.max(job.size, 1)}" /></svg>
    <div v-if="job && job.problem" class="picture-problem" role="alert">{{ job.problem }}<button type="button" @click="dropJob(job)">×</button></div>
    <div v-if="!readonly" class="picture-tools">
      <input ref="input" type="file" class="sr" tabindex="-1" accept="image/png,image/jpeg,image/webp,image/gif" :aria-label="t('Choose a picture')" @change="choose">
      <button type="button" :title="t('Choose a picture')" :aria-label="t('Choose a picture')" @click="input.click()">✎</button>
      <button v-if="hasCamera()" type="button" :title="t('Take a photo')" :aria-label="t('Take a photo')" @click="taking = true">◉</button>
      <button v-if="file" type="button" :title="t('Remove')" :aria-label="t('Remove the picture')" @click="$emit('update:modelValue', null)">×</button>
    </div>
    <CameraBox v-if="taking" @taken="taken" @close="taking = false" />
  </div>
</template>
