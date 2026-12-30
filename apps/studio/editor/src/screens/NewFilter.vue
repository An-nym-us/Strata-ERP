<script>
// A new filter for everybody: what it is called and its rules, made with the client's own rule builder. How many records it
// finds is asked of the server, so that one that finds nothing, or cannot be asked, is seen before it is there.
import { computed, reactive, ref, watch } from 'vue'

import { api } from '@client/server/api.js'
import RuleGroup from '@client/search/RuleGroup.vue'
import DialogBox from '@client/shared/DialogBox.vue'
import { fieldsOf } from '@client/shared/exchange.js'
import { t } from '@client/shared/texts.js'
import { domainOf, groupIsWhole, newGroup, newRule, searchableFields, wordsOf } from '@client/search/conditions.js'
import { focus } from '@client/shared/focus.js'
import { attempt } from '@client/shared/store.js'
import { useSide } from '../kit/own-side.js'

const PAUSE = 400 // milliseconds without typing before the server is asked

export default {
  name: 'NewFilter',
  directives: { focus },
  components: { DialogBox, RuleGroup },
  emits: ['close', 'add'],

  setup(_props, { emit, expose }) {
    expose({})
    const screen = useSide()
    const fields = ref([])
    const group = reactive(newGroup())
    const name = ref('')
    const found = ref(null)
    attempt(async () => {
      fields.value = searchableFields(await fieldsOf(screen.model))
      if (fields.value.length) {
        group.rules.push(newRule(fields.value[0]))
      }
    })
    const whole = computed(() => fields.value.length > 0 && groupIsWhole(group, fields.value))
    const conditions = computed(() => (whole.value ? domainOf(group, fields.value) : null))
    const words = computed(() => (whole.value ? wordsOf(group, fields.value) : ''))
    let waiting = 0
    watch(
      () => JSON.stringify(conditions.value),
      (asked) => {
        found.value = null
        clearTimeout(waiting)
        if (conditions.value) {
          waiting = setTimeout(async () => {
            const got = await api.model(screen.model, 'count', { domain: conditions.value }, true).catch(() => null)
            if (asked === JSON.stringify(conditions.value)) {
              found.value = got ? got.count : null
            }
          }, PAUSE)
        }
      },
    )
    const add = () => whole.value && emit('add', { label: name.value.trim() || words.value, conditions: conditions.value })
    return { fields, group, name, words, whole, found, add, t }
  },
}
</script>

<template>
  <DialogBox :title="t('New filter')" wide @close="$emit('close')">
    <label class="st-row"><span class="st-label">{{ t('What people see') }}</span><input v-model="name" v-focus type="text" maxlength="100" :placeholder="words || t('Waiting for an answer')"></label>
    <RuleGroup v-if="fields.length" :group="group" :fields="fields" />
    <p class="st-hint" aria-live="polite">{{ found === null ? '' : t('Records it finds now: {0}', found) }}</p>
    <template #foot>
      <button class="btn" type="button" @click="$emit('close')">{{ t('Cancel') }}</button>
      <button class="btn primary" type="button" :disabled="!whole" @click="add">{{ t('Add') }}</button>
    </template>
  </DialogBox>
</template>
