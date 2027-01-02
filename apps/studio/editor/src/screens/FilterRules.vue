<script>
// The rules of a filter, of one that was made in Studio or of an app's own: in words, and to be changed in the window they were made in.
import { ref, watch } from 'vue'

import { rulesFrom, searchableFields, wordsOf } from '@client/search/conditions.js'
import { fieldsOf } from '@client/shared/exchange.js'
import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import NewFilter from './NewFilter.vue'

export default {
  name: 'FilterRules',
  components: { NewFilter, PanelPart, StudioIcon },
  // conditions: null where an app wrote some that are no rules; changed: others than it ships; starts: the windows that start with it
  props: { model: String, conditions: { type: Array, default: null }, changed: Boolean, starts: { type: Array, default: () => [] } },
  // remake: { conditions, before, words }, what the rules say in words as they were and as they are now; ship: an app's are to be back
  emits: ['remake', 'ship'],

  setup(props, { emit, expose }) {
    expose({})
    const words = ref('')
    const isUnread = ref(false)
    const isChanging = ref(false)
    watch(
      () => props.conditions,
      async (conditions) => {
        const fields = searchableFields(await fieldsOf(props.model).catch(() => []))
        const group = conditions && (await rulesFrom(conditions, fields, fieldsOf))
        if (props.conditions === conditions) {
          words.value = group ? wordsOf(group, fields) : ''
          isUnread.value = !group
        }
      },
      { immediate: true },
    )
    const change = ({ label, conditions }) => {
      isChanging.value = false
      emit('remake', { conditions, before: words.value, words: label })
    }
    return { words, isUnread, isChanging, change, t }
  },
}
</script>

<template>
  <PanelPart :title="t('Which records it finds')">
    <p v-if="words" class="st-deed">{{ words }}</p>
    <p v-else-if="isUnread" class="st-hint">{{ t('The rules of this filter cannot be shown here.') }}</p>
    <button type="button" class="st-button" @click="isChanging = true"><StudioIcon name="choice" />{{ t('Change the rules...') }}</button>
    <button v-if="changed" type="button" class="st-button" @click="$emit('ship')"><StudioIcon name="undo" />{{ t('As the app has it') }}</button>
    <p v-for="window in starts" :key="window" class="st-hint">{{ t('"{0}" starts with this filter. It will find the same as here.', window) }}</p>
  </PanelPart>
  <NewFilter v-if="isChanging" :model="model" :title="t('Which records?')" :conditions="conditions" :unread="!conditions" unnamed :go="t('Change it')" @close="isChanging = false" @add="change" />
</template>
