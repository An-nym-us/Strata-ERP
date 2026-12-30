<script>
// The rules of a filter that was made in Studio: in words, and to be changed in the window they were made in.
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
  props: { model: String, conditions: Array },
  // remake: { conditions, before, words }, what the rules say in words as they were and as they are now
  emits: ['remake'],

  setup(props, { emit, expose }) {
    expose({})
    const words = ref('')
    const isChanging = ref(false)
    watch(
      () => props.conditions,
      async (conditions) => {
        const fields = searchableFields(await fieldsOf(props.model).catch(() => []))
        const group = await rulesFrom(conditions, fields, fieldsOf)
        if (props.conditions === conditions) {
          words.value = group ? wordsOf(group, fields) : ''
        }
      },
      { immediate: true },
    )
    const change = ({ label, conditions }) => {
      isChanging.value = false
      emit('remake', { conditions, before: words.value, words: label })
    }
    return { words, isChanging, change, t }
  },
}
</script>

<template>
  <PanelPart :title="t('Which records it finds')">
    <p v-if="words" class="st-deed">{{ words }}</p>
    <button type="button" class="st-button" @click="isChanging = true"><StudioIcon name="choice" />{{ t('Change the rules...') }}</button>
  </PanelPart>
  <NewFilter v-if="isChanging" :model="model" :title="t('Which records?')" :conditions="conditions" unnamed :go="t('Change it')" @close="isChanging = false" @add="change" />
</template>
