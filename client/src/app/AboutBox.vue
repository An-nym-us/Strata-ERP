<script>
// "About Strata", from the person's menu: which version answers here and which interface its apps are built for, as whoever
// asks for help or writes an app is asked first; for an administrator the apps installed too.
import { onMounted, ref } from 'vue'

import { api } from '../server/api.js'
import { t } from '../shared/texts.js'
import DialogBox from '../shared/DialogBox.vue'
import { focus } from '../shared/focus.js'

export default {
  name: 'AboutBox',
  directives: { focus },
  components: { DialogBox },
  emits: ['close'],

  setup(_props, { expose }) {
    expose({})
    const info = ref(null)
    const problem = ref('')
    onMounted(async () => {
      try {
        info.value = await api.info() // asked each time: the server may have been started anew since the page was
      } catch (failure) {
        problem.value = failure.message
      }
    })
    return { info, problem, t }
  },
}
</script>

<template>
  <DialogBox middle :title="t('About Strata')" @close="$emit('close')">
    <div class="about">
      <span class="brand-mark" />
      <p v-if="problem" role="alert">{{ problem }}</p>
      <dl v-else class="about-facts">
        <dt>{{ t('Version') }}</dt><dd class="about-version">{{ info ? info.version : '…' }}</dd>
        <dt>{{ t('Interface for apps') }}</dt><dd>{{ info ? info.interface : '…' }}</dd>
        <template v-if="info && info.installed"><dt>{{ t('Apps installed') }}</dt><dd>{{ info.installed.join(', ') }}</dd></template>
      </dl>
    </div>
    <template #foot><span class="grow" /><button v-focus class="btn primary" type="button" @click="$emit('close')">{{ t('Close') }}</button></template>
  </DialogBox>
</template>
