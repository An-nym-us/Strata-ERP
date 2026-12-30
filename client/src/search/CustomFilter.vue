<script>
// "Add Custom Filter": rules built from the fields of the model this person may see, added to the search as one facet; and
// the facet that was pressed, as rules to change. In debug mode the conditions can be read and written as they are.
import { computed, onMounted, reactive, ref } from 'vue'

import { debugMode } from '../debug/debug-mode.js'
import { fieldsOf } from '../shared/exchange.js'
import { addRule, groupIsWhole, keptFilter, newGroup, searchableFields } from './conditions.js'
import { t } from '../shared/texts.js'
import { givenForLife } from '../shared/for-life.js'
import DialogBox from '../shared/DialogBox.vue'
import RuleGroup from './RuleGroup.vue'

const ARCHIVED_TOO = ['active', 'in', [true, false]] // asked beside the rules: archived records are left out otherwise

// The conditions a person wrote, or null while they are no list of conditions.
export function writtenDomain(text) {
  try {
    const said = JSON.parse(text)
    const isCondition = (one) => ['&', '|', '!'].includes(one) || (Array.isArray(one) && one.length === 3 && typeof one[0] === 'string' && typeof one[1] === 'string')
    return Array.isArray(said) && said.length && said.every(isCondition) ? said : null
  } catch {
    return null
  }
}

export default {
  name: 'CustomFilter',
  components: { DialogBox, RuleGroup },
  props: { model: String, group: Object, domain: Array }, // group, domain: what the pressed facet asks, as rules and as conditions
  emits: ['close', 'add'],

  setup(props, { emit, expose }) {
    expose({})
    const { group, domain } = givenForLife(props, 'group', 'domain')
    const fields = ref([])
    const hasArchived = ref(false)
    const archived = ref(false)
    const rules = reactive(group || newGroup())
    const code = ref(domain && !group ? JSON.stringify(domain) : null) // the conditions being written; null while the rules are used
    onMounted(async () => {
      const all = await fieldsOf(props.model)
      fields.value = searchableFields(all)
      hasArchived.value = all.some((field) => field.name === 'active' && field.type === 'boolean' && field.searchable)
      if (!rules.rules.length) {
        addRule(rules, fields.value)
      }
    })
    const whole = computed(() => (code.value === null ? groupIsWhole(rules, fields.value) : writtenDomain(code.value) !== null))
    const made = () => {
      if (code.value !== null) {
        return { domain: writtenDomain(code.value), words: code.value.trim() }
      }
      const kept = keptFilter(rules, fields.value)
      return archived.value ? { domain: [...kept.domain, ARCHIVED_TOO], words: `${kept.words} (${t('archived too')})` } : kept
    }
    const add = () => whole.value && emit('add', made())
    const writeIt = () => (code.value = JSON.stringify(whole.value ? made().domain : []))
    return { fields, rules, whole, add, code, writeIt, hasArchived, archived, debugMode, t }
  },
}
</script>

<template>
  <DialogBox :title="domain ? t('Change the filter') : t('Add Custom Filter')" wide @close="$emit('close')">
    <p class="dialog-lead">{{ t('Records that meet these rules are shown; the rules of a field that leads to other records are about those records.') }}</p>
    <textarea v-if="code !== null" v-model="code" class="f-input rule-code" rows="6" spellcheck="false" :aria-label="t('Conditions')" />
    <template v-else>
      <RuleGroup v-if="fields.length" :group="rules" :fields="fields" />
      <label v-if="hasArchived" class="rule-archived"><input v-model="archived" type="checkbox"> {{ t('Include archived') }}</label>
    </template>
    <button v-if="debugMode.on && code === null" class="btn quiet rule-write" type="button" @click="writeIt">{{ t('Write the conditions') }}</button>
    <template #foot>
      <button class="btn" type="button" @click="$emit('close')">{{ t('Cancel') }}</button>
      <button class="btn primary" type="button" :disabled="!whole" @click="add">{{ domain ? t('Apply') : t('Add') }}</button>
    </template>
  </DialogBox>
</template>
