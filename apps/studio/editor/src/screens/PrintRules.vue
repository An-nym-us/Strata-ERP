<script>
// Asks when a part of a document is printed: up to five conditions on the record, all of which hold. Paper asks less than a filter does
// (waysOf in paper.js). A condition an app wrote that cannot be made here is shown in words, and can only be taken away.
import { computed } from 'vue'

import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { givenForLife } from '@client/shared/for-life.js'
import { useSide } from '../kit/own-side.js'
import RuleRows from './RuleRows.vue'
import { ruleFrom, ruledBy, rulesWords, wayAt, waysOf } from './paper.js'
import { ruleRows } from './rules.js'

export default {
  name: 'PrintRules',
  components: { DialogBox, RuleRows },
  props: { rules: Array },
  emits: ['close', 'done'],

  setup(props, { emit, expose }) {
    expose({})
    const { fields } = useSide()
    const { rules } = givenForLife(props, 'rules') // as they are when the window opens
    const rows = ruleRows(rules, ruledBy(fields), { waysOf, wayAt, ruleFrom })
    const made = computed(rows.made)
    const isWhole = computed(() => made.value.every(Boolean))
    const words = computed(() => (isWhole.value ? made.value.length ? t('Printed only when {0}.', rulesWords(made.value, fields)) : t('Always printed.') : ''))
    const done = () => isWhole.value && emit('done', made.value)
    return { ...rows, rows, isWhole, words, wordsOf: (rule) => rulesWords([rule], fields), done, t }
  },
}
</script>

<template>
  <DialogBox :title="t('When is it printed?')" wide @close="$emit('close')">
    <RuleRows :rows="rows" :words-of="wordsOf" />
    <p class="st-hint" aria-live="polite">{{ words || t('Something is missing in a condition.') }}</p>
    <template #foot>
      <button type="button" class="btn" @click="$emit('close')">{{ t('Cancel') }}</button>
      <button type="button" class="btn primary" :disabled="!isWhole" @click="done">{{ t('Done') }}</button>
    </template>
  </DialogBox>
</template>
