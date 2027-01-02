<script>
// One day or moment that is typed in, as the options of its view say: a whole one, a month, a year, or a time alone. What is
// wrong with it, and that it is still to come, is told under it and never refused here.
import { computed, ref, useId } from 'vue'

import { session } from '../server/api.js'
import { t } from '../shared/texts.js'
import { boxKind, boxLimits, boxText, dateOptions, dateTrouble, dayNow, isLater, valueOfBox } from './date-options.js'

const isWholeYear = (text) => /^[1-9]\d{3}$/u.test(text)

// The twelve months in the person's language: [{ value: '01', label: 'January' }, ...].
function monthNames() {
  const names = new Intl.DateTimeFormat((session.lang || 'en').replaceAll('_', '-'), { month: 'long', timeZone: 'UTC' })
  return Array.from({ length: 12 }, (_, at) => ({ value: String(at + 1).padStart(2, '0'), label: names.format(Date.UTC(2001, at, 1)) }))
}

export default {
  name: 'DateField',
  props: { field: Object, attrs: Object, modelValue: String, values: Object, label: String },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const id = useId()
    const said = computed(() => dateOptions(props.attrs))
    const kind = computed(() => boxKind(said.value, props.field))
    const limits = computed(() => boxLimits(said.value, props.field))
    const months = computed(monthNames)
    // What is being typed: its text, the value that was made of it, and the value there was before. The box keeps the text until
    // it is left, so that a rounded time or a half typed year is not put in under the fingers.
    const typed = ref(null)
    const isTyping = computed(() => typed.value !== null && typed.value.gave === (props.modelValue || null))
    const text = computed(() => (isTyping.value ? typed.value.text : boxText(props.modelValue, props.field, said.value)))
    const give = (next) => {
      const before = isTyping.value ? typed.value.before : props.modelValue
      const gave = valueOfBox(next, { field: props.field, said: said.value, before })
      typed.value = { text: next, gave, before }
      if (gave !== (props.modelValue || null)) {
        emit('update:modelValue', gave)
      }
    }
    const leave = () => (typed.value = null)

    // A month and a year beside each other make one value: a month without a year is of this year, a year without a month begins
    // in January.
    const yearTyped = ref(null) // the text of the year's box while it is no whole year yet
    const month = computed(() => text.value.slice(5))
    const year = computed(() => yearTyped.value ?? text.value.slice(0, 4))
    const giveMonth = (next) => give(next && `${text.value.slice(0, 4) || dayNow().slice(0, 4)}-${next}`)
    const typeYear = (next) => {
      yearTyped.value = isWholeYear(next) ? null : next
      if (isWholeYear(next)) {
        give(kind.value === 'month' ? `${next}-${month.value || '01'}` : next)
      }
    }
    // An emptied box empties the field; what is no year leaves the one there was.
    const leaveYear = (next) => {
      if (!next.trim()) {
        give('')
      }
      yearTyped.value = null
    }

    // While a year is half typed ("0202-12-31") it is not told that this is long ago.
    const trouble = computed(() => (isTyping.value && /^0\d{3}-/u.test(text.value) ? '' : dateTrouble(props.attrs, props.field, { ...props.values, [props.field.name]: props.modelValue })))
    const later = computed(() => said.value.warnsFuture && isLater(props.modelValue, props.field))
    const told = computed(() => ({
      'aria-invalid': trouble.value ? 'true' : null,
      'aria-describedby': [trouble.value && `${id}-trouble`, later.value && `${id}-later`].filter(Boolean).join(' ') || null,
    }))
    return { id, said, kind, limits, months, text, give, leave, month, year, giveMonth, typeYear, leaveYear, trouble, later, told, t }
  },
}
</script>

<template>
  <span class="date-field">
    <span v-if="kind === 'month'" class="date-parts" role="group" :aria-label="label">
      <select class="f-input" v-bind="told" :aria-label="t('Month')" :value="month" @change="giveMonth($event.target.value)" @blur="leave">
        <option value="" />
        <option v-for="one in months" :key="one.value" :value="one.value">{{ one.label }}</option>
      </select>
      <input type="text" inputmode="numeric" maxlength="4" autocomplete="off" class="date-year f-input" v-bind="told" :aria-label="t('Year')" :value="year" @input="typeYear($event.target.value)" @change="leaveYear($event.target.value)" @blur="leave">
    </span>
    <input v-else-if="kind === 'year'" type="text" inputmode="numeric" maxlength="4" autocomplete="off" class="date-year f-input" v-bind="told" :aria-label="label" :value="year" @input="typeYear($event.target.value)" @change="leaveYear($event.target.value)" @blur="leave">
    <input v-else :type="kind" class="f-input" v-bind="told" :min="limits.min" :max="limits.max" :step="limits.step" :aria-label="label" :value="text" @change="give($event.target.value)" @blur="leave">
    <span v-if="trouble" :id="`${id}-trouble`" class="date-trouble" role="alert">{{ trouble }}</span>
    <span v-if="said.warnsFuture" :id="`${id}-later`" class="date-later warning" role="status"><template v-if="later"><b aria-hidden="true">!</b> {{ t('This is still to come.') }}</template></span>
  </span>
</template>
