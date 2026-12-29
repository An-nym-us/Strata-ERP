<script>
// Takes a photo with the device's camera: what it sees, live, and a button. The browser asks the
// person first; the camera is let go as soon as this closes.
import { onBeforeUnmount, onMounted, ref } from 'vue'

import { t } from '../shared/texts.js'
import DialogBox from '../shared/DialogBox.vue'

export default {
  name: 'CameraBox',
  components: { DialogBox },
  emits: ['taken', 'close'],

  setup(props, { emit, expose }) {
    expose({})
    const video = ref(null)
    const ready = ref(false)
    const problem = ref('')
    let stream = null
    let open = true
    const letGo = () => stream && stream.getTracks().forEach((track) => track.stop())
    onMounted(async () => {
      try {
        stream = await navigator.mediaDevices.getUserMedia({ video: { facingMode: 'user', width: { ideal: 1280 } } })
        if (!open) {
          letGo()
          return
        }
        video.value.srcObject = stream
        await video.value.play()
        ready.value = true
      } catch {
        problem.value = t('The camera cannot be used. Allow it in the browser, or choose a picture instead.')
      }
    })
    onBeforeUnmount(() => {
      open = false
      letGo()
    })
    const take = async () => {
      const canvas = Object.assign(document.createElement('canvas'), { width: video.value.videoWidth, height: video.value.videoHeight })
      canvas.getContext('2d').drawImage(video.value, 0, 0)
      const bytes = await new Promise((done) => {
        canvas.toBlob(done, 'image/jpeg', 0.9)
      })
      emit('taken', new File([bytes], `${t('Photo')}.jpg`, { type: 'image/jpeg' }))
    }
    return { video, ready, problem, take, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Take a photo')" @close="$emit('close')">
    <p v-if="problem">{{ problem }}</p>
    <div v-else class="camera" :class="{ready}"><video ref="video" muted playsinline /></div>
    <template #foot><span class="grow" /><button class="btn quiet" type="button" @click="$emit('close')">{{ t('Cancel') }}</button><button v-if="!problem" class="btn primary" type="button" :disabled="!ready" @click="take">{{ t('Take the photo') }}</button></template>
  </DialogBox>
</template>
