<script>
// A new filter for everybody, or the rules of an entry in a menu (EntryWork.vue): what it is called and its rules, made with the
// client's own rule builder. How many records it finds is asked of the server, so that one that finds nothing, or cannot be asked,
// is seen before it is there.
import { computed, reactive, ref, watch } from 'vue'

import { api } from '@client/server/api.js'
import RuleGroup from '@client/search/RuleGroup.vue'
import DialogBox from '@client/shared/DialogBox.vue'
import { dated } from '@client/shared/domain.js'
import { fieldsOf } from '@client/shared/exchange.js'
import { t } from '@client/shared/texts.js'
import { domainOf, groupIsWhole, newGroup, newRule, rulesFrom, searchableFields, wordsOf } from '@client/search/conditions.js'
import { focus } from '@client/shared/focus.js'
import { attempt } from '@client/shared/store.js'
import { askedFirst } from './fields.js'

const PAUSE = 400 // milliseconds without typing before the server is asked

export default {
  name: 'NewFilter',
  components: { DialogBox, RuleGroup },
  directives: { focus },
  // unnamed: only the rules are asked for; undated: no days in words; go: what the last button says; conditions: to be changed; unread: they are no rules
  props: { model: String, title: { type: String, default: '' }, unnamed: Boolean, undated: Boolean, go: { type: String, default: '' }, conditions: { type: Array, default: null }, unread: Boolean },
  emits: ['close', 'add'],

  setup(props, { emit, expose }) {
    expose({})
    const fields = ref([])
    const group = reactive(newGroup())
    const name = ref('')
    const found = ref(null)
    const given = () => props.conditions // as they are when the window opens
    const isUnread = ref(false) // there are conditions no rule can show
    attempt(async () => {
      fields.value = searchableFields(await fieldsOf(props.model))
      const read = given() && (await rulesFrom(given(), fields.value, fieldsOf))
      isUnread.value = props.unread || (Boolean(given()) && !read)
      if (read) {
        Object.assign(group, read)
      } else if (fields.value.length) {
        group.rules.push(newRule(askedFirst(fields.value)))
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
            const known = Object.fromEntries(fields.value.map((field) => [field.name, field]))
            const got = await api.model(props.model, 'count', { domain: dated(conditions.value, known) }, true).catch(() => null)
            if (asked === JSON.stringify(conditions.value)) {
              found.value = got ? got.count : null
            }
          }, PAUSE)
        }
      },
    )
    const add = () => whole.value && emit('add', { label: name.value.trim() || words.value, conditions: conditions.value })
    return { fields, group, name, words, whole, found, isUnread, add, t }
  },
}
</script>

<template>
  <DialogBox :title="title || t('New filter')" wide @close="$emit('close')">
    <label v-if="!unnamed" class="st-row"><span class="st-label">{{ t('What people see') }}</span><input v-model="name" v-focus type="text" maxlength="100" :placeholder="words || t('Waiting for an answer')"></label>
    <p v-if="isUnread" class="st-warning">{{ t('The rules there are cannot be shown here. What you choose now takes their place.') }}</p>
    <RuleGroup v-if="fields.length" :group="group" :fields="fields" :linked="undated" />
    <p class="st-found st-hint" aria-live="polite">{{ found === null ? '' : t('Records it finds now: {0}', found) }}</p>
    <template #foot>
      <button class="btn" type="button" @click="$emit('close')">{{ t('Cancel') }}</button>
      <button class="btn primary" type="button" :disabled="!whole" @click="add">{{ go || t('Add') }}</button>
    </template>
  </DialogBox>
</template>
