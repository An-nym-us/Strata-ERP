<script>
// The window of the bar over words (WordTools.vue) in which it is chosen where they lead, and whether that opens in a new tab.
import { computed, ref, watch } from 'vue'
import { PanelSwitch, t } from 'studio-kit'

import LinkPicker from './LinkPicker.vue'
import { leadsToPage } from './choices.js'

export default {
  name: 'WordLink',
  components: { LinkPicker, PanelSwitch },
  // The link the words have now.
  props: { to: { type: String, default: '' }, isNew: Boolean },
  emits: ['done'],

  setup(props, { emit, expose }) {
    expose({})
    const link = ref('')
    const picker = ref(null)
    const isNewTab = ref(false)
    watch(() => [props.to, props.isNew], ([to, isNew]) => {
      link.value = to
      isNewTab.value = isNew
    }, { immediate: true })
    const canBeNew = computed(() => leadsToPage({ to: link.value }))
    const finish = async () => {
      if (await picker.value.settle()) {
        emit('done', { to: link.value, isNew: canBeNew.value && isNewTab.value })
      }
    }
    return { picker, link, isNewTab, canBeNew, finish, t }
  },
}
</script>

<template>
  <form class="ws-word-link" @submit.prevent="finish"><LinkPicker ref="picker" v-model="link" :none="t('No link')" />
    <PanelSwitch v-if="canBeNew" v-model="isNewTab" :label="t('Opens in a new tab')" />
    <button type="submit">{{ t('Done') }}</button></form>
</template>
