<script>
// One group of a custom filter's rules: whether all, any or none of them must hold, and each rule as a line (a field, what
// is asked of it, a value), a group within it, or the rules of the records a field leads to. Fields are only those the
// server described to this person; the server checks them again when it is asked.
import { watch } from 'vue'

import { fieldsOf, nameFieldOf } from '../shared/exchange.js'
import { LINKS, addBranch, addRule, chooseMode, emptyValue, newGroup, newRule, offeredFor, operatorsFor, removeRule, searchableFields, spansOffered } from './conditions.js'
import { t } from '../shared/texts.js'
import Many2manyTags from '../fields/Many2manyTags.vue'

const DEEPEST = 4 // groups within groups: the server takes 8 "any" within one another, a person rarely wants more than this
const BOXES = { text: 'text', number: 'number', date: 'date', datetime: 'datetime-local' } // the box each kind of value is typed in

// `linked`: the rules are about the records a field leads to.
export default {
  name: 'RuleGroup',
  components: { Many2manyTags },
  props: { group: Object, fields: Array, deep: { type: Number, default: 0 }, linked: Boolean },

  setup(props, { expose }) {
    expose({})
    const fieldOf = (rule) => props.fields.find((field) => field.name === rule.field)
    const operatorOf = (rule) => operatorsFor(fieldOf(rule))[rule.at]
    const boxOf = (rule) => BOXES[operatorOf(rule).value]
    // The rules of the records a field leads to are about that model's fields: asked when the branch is opened.
    const openBranch = async (rule) => {
      const operator = operatorOf(rule)
      if (!operator.branch) {
        rule.group = null
        return
      }
      rule.group ||= newGroup()
      const field = fieldOf(rule)
      const fieldsBelow = searchableFields(await fieldsOf(field.model).catch(() => []))
      if (fieldOf(rule) !== field || !rule.group) {
        return // the rule is about something else by now
      }
      rule.fieldsBelow = fieldsBelow
      if (rule.group.rules.length === 0) {
        addRule(rule.group, fieldsBelow)
      }
    }
    const pickField = (rule, name) => {
      Object.assign(rule, newRule(props.fields.find((field) => field.name === name)), { fieldsBelow: null, nameField: undefined })
      openBranch(rule)
    }
    const pickOperator = (rule, at) => {
      const before = operatorOf(rule)
      rule.at = Number(at)
      const now = operatorOf(rule)
      if (before.value !== now.value || before.two !== now.two) {
        rule.value = emptyValue(now)
      }
      openBranch(rule)
    }
    // Whether the records a rule's field leads to have a name to search, asked as soon as there is such a rule. Where they
    // have none, the rule asks the first of what is left.
    const learnName = async (rule) => {
      const field = fieldOf(rule)
      const nameField = await nameFieldOf(field.model).catch(() => '')
      if (fieldOf(rule) !== field) {
        return // the rule is about something else by now
      }
      rule.nameField = nameField
      if (!nameField && operatorOf(rule).named) {
        pickOperator(rule, offeredFor(rule, field, props.linked)[0].at)
      }
    }
    const isUnnamed = (rule) => rule.kind !== 'group' && rule.nameField === undefined && LINKS.includes(fieldOf(rule).type)
    watch(() => props.group.rules.filter(isUnnamed), (rules) => rules.forEach(learnName), { immediate: true })
    const toggleChoice = (rule, key) => {
      const at = rule.value.indexOf(key)
      return at < 0 ? rule.value.push(key) : rule.value.splice(at, 1)
    }
    return { DEEPEST, spansOffered, fieldOf, operatorOf, offeredFor, boxOf, addRule, addBranch, pickField, pickOperator, toggleChoice, chooseMode, removeRule, t }
  },
}
</script>

<template>
  <div class="rule-group" :class="{inner: deep > 0}">
    <div class="rule-mode">
      <select :value="group.mode" class="f-input" :aria-label="t('Which of the rules')" @change="chooseMode(group, $event.target.value)">
        <option value="all">{{ t('All of these') }}</option>
        <option value="any">{{ t('Any of these') }}</option>
        <option value="none">{{ t('None of these') }}</option>
      </select>
    </div>
    <div v-for="(rule, at) in group.rules" :key="at" class="rule-line">
      <template v-if="rule.kind === 'group'">
        <rule-group :group="rule.group" :fields="fields" :deep="deep + 1" :linked="linked" />
      </template>
      <template v-else>
        <div class="rule-parts">
          <select class="f-input rule-field" :value="rule.field" :aria-label="t('Field')" @change="pickField(rule, $event.target.value)">
            <option v-for="field in fields" :key="field.name" :value="field.name">{{ field.label }}</option>
          </select>
          <select class="f-input rule-op" :value="rule.at" :aria-label="t('Condition')" @change="pickOperator(rule, $event.target.value)">
            <option v-for="operator in offeredFor(rule, fieldOf(rule), linked)" :key="operator.at" :value="operator.at">{{ operator.label }}</option>
          </select>
          <template v-if="boxOf(rule) && operatorOf(rule).two">
            <input v-model="rule.value.from" class="f-input rule-value" :type="boxOf(rule)" step="any" :aria-label="t('From')">
            <input v-model="rule.value.to" class="f-input rule-value" :type="boxOf(rule)" step="any" :aria-label="t('To')">
          </template>
          <input v-else-if="boxOf(rule)" v-model="rule.value" class="f-input rule-value" :type="boxOf(rule)" step="any" :aria-label="t('Value')">
          <select v-else-if="operatorOf(rule).value === 'span'" v-model="rule.value" class="f-input rule-value" :aria-label="t('Value')">
            <option v-for="one in spansOffered()" :key="one.value" :value="one.value">{{ one.label }}</option>
          </select>
          <Many2manyTags v-else-if="operatorOf(rule).value === 'records'" v-model="rule.value" class="rule-value" :field="fieldOf(rule)" :placeholder="t('Choose a record')" />
          <span v-else-if="operatorOf(rule).value === 'choices'" class="rule-choices">
            <label v-for="choice in fieldOf(rule).selection || []" :key="choice.value"><input type="checkbox" :checked="rule.value.includes(choice.value)" @change="toggleChoice(rule, choice.value)"> {{ choice.label }}</label>
          </span>
        </div>
        <rule-group v-if="operatorOf(rule).branch && rule.group && rule.fieldsBelow && deep < DEEPEST" :group="rule.group" :fields="rule.fieldsBelow" :deep="deep + 1" linked />
      </template>
      <button class="rule-x tag-x" type="button" :aria-label="t('Delete')" @click="removeRule(group, at)">×</button>
    </div>
    <div class="rule-add">
      <button class="btn" type="button" :disabled="!fields.length" @click="addRule(group, fields)">+ {{ t('Rule') }}</button>
      <button v-if="deep < DEEPEST" class="btn" type="button" :disabled="!fields.length" @click="addBranch(group, fields)">+ {{ t('Group') }}</button>
    </div>
  </div>
</template>
