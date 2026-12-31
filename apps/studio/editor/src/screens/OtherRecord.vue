<script>
// Asks which record a document is shown with, found as in any field that links to one.
import { onMounted, ref } from 'vue'

import { attempt } from '@client/shared/store.js'
import DialogBox from '@client/shared/DialogBox.vue'
import Many2oneField from '@client/fields/Many2oneField.vue'
import { t } from '@client/shared/texts.js'
import { oneAtATime } from '@client/shared/one-at-a-time.js'
import { useSide } from '../kit/own-side.js'

export default {
  name: 'OtherRecord',
  components: { Many2oneField, DialogBox },
  emits: ['close'],

  setup(_props, { emit, expose }) {
    expose({})
    const side = useSide()
    const busy = ref(false)
    const take = oneAtATime(async (record) => {
      if (record) {
        await attempt(async () => {
          await side.documents.show(record.id)
          emit('close')
        })
      }
    }, busy)
    const asked = ref(null)
    onMounted(() => asked.value.querySelector('input').focus()) // it is all there is to do here
    return { found: { model: side.model }, busy, take, asked, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Another record')" :busy="busy" @close="$emit('close')">
    <p class="st-hint">{{ t('It is only for looking: nothing in the record is changed.') }}</p>
    <div ref="asked" class="st-finds st-row"><span class="st-label">{{ t('Show it with') }}</span><Many2oneField :field="found" :model-value="null" :placeholder="t('Type to find one')" @update:model-value="take" /></div>
  </DialogBox>
</template>
