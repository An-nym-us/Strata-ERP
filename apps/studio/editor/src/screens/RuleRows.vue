<script>
// The rows of a window in which rules are put together: a field, what is asked of it, and the value; one below the other, five at the
// most. `rows`: what they are worked with (ruleRows in rules.js), which the window reads the rules from; `wordsOf`: the words of a
// rule that cannot be made here.
import { t } from '@client/shared/texts.js'
import { givenForLife } from '@client/shared/for-life.js'
import Many2manyTags from '@client/fields/Many2manyTags.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { MOST_RULES, MOST_VALUES } from './rules.js'

const BOXES = { text: 'text', number: 'number', date: 'date', datetime: 'datetime-local' }

export default {
  name: 'RuleRows',
  components: { Many2manyTags, StudioIcon },
  props: { rows: Object, wordsOf: Function },

  setup(props, { expose }) {
    expose({})
    const { lines, offered, add, turn, fieldOf, wayOf, waysOf } = givenForLife(props, 'rows').rows
    const isFull = (line, value) => line.typed.length >= MOST_VALUES && !line.typed.includes(value)
    const tick = (line, value, on) => (line.typed = on ? [...line.typed, value] : line.typed.filter((one) => one !== value))
    return { lines, offered, add, turn, fieldOf, wayOf, waysOf, isFull, tick, BOXES, MOST_RULES, MOST_VALUES, t }
  },
}
</script>

<template>
  <ul class="st-rules">
    <li v-for="(line, nth) in lines" :key="nth">
      <span v-if="line.rule">{{ wordsOf(line.rule) }}</span>
      <template v-else>
        <select :value="line.name" :aria-label="t('Field')" @change="turn(line, {name: $event.target.value, way: 0})"><option v-for="field in offered" :key="field.name" :value="field.name">{{ field.label }}</option></select>
        <select :value="line.way" :aria-label="t('Condition')" @change="turn(line, {way: Number($event.target.value)})"><option v-for="(way, at) in waysOf(fieldOf(line))" :key="at" :value="at">{{ way.label() }}</option></select>
        <select v-if="wayOf(line).value === 'choice'" v-model="line.typed" :aria-label="t('Value')"><option value="" disabled>{{ t('Choose') }}</option><option v-for="choice in fieldOf(line).selection" :key="choice.value" :value="choice.value">{{ choice.label }}</option></select>
        <span v-else-if="wayOf(line).value === 'choices'" class="st-ticks" role="group" :aria-label="t('Value')"><label v-for="choice in fieldOf(line).selection" :key="choice.value"><input type="checkbox" :checked="line.typed.includes(choice.value)" :disabled="isFull(line, choice.value)" @change="tick(line, choice.value, $event.target.checked)">{{ choice.label }}</label></span>
        <Many2manyTags v-else-if="wayOf(line).value === 'records'" :field="fieldOf(line)" :model-value="line.typed" :readonly="false" @update:model-value="line.typed = $event.slice(0, MOST_VALUES)" />
        <input v-else-if="BOXES[wayOf(line).value]" v-model="line.typed" :type="BOXES[wayOf(line).value]" step="any" :aria-label="t('Value')">
      </template>
      <button type="button" class="quiet st-button" :title="t('Take this condition away')" :aria-label="t('Take this condition away')" @click="lines.splice(nth, 1)"><StudioIcon name="x" /></button>
    </li>
  </ul>
  <button v-if="offered.length && lines.length < MOST_RULES" type="button" class="st-button" @click="add()"><StudioIcon name="plus" />{{ lines.length ? t('And a condition...') : t('Only when...') }}</button>
</template>
