<script>
// Choosing for a whole dashboard: a time, records, a few choices or a word. Everything counts at once; `choose` is said with what is chosen.
import { computed, ref, watch } from 'vue'

import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import Many2manyTags from '@client/fields/Many2manyTags.vue'
import { t } from '@client/shared/texts.js'
import { LONGEST_WORD, ME, MOST_CHOSEN, wordsFor } from './chosen.js'
import { ANY, PERIODS, isTime } from './periods.js'

// The two days of what is chosen; none of a period and of what is no time.
const daysOf = (value) => (value.includes('~') ? value.split('~') : ['', ''])

export default {
  name: 'FilterWindow',
  directives: { focus },
  components: { DialogBox, Many2manyTags },
  props: { filter: Object, value: [String, Array] },
  emits: ['choose', 'close'],

  setup(props, { emit, expose }) {
    expose({})
    const nothing = computed(() => wordsFor(props.filter, ''))
    const periods = [[ANY, PERIODS[0][1]], ...PERIODS.slice(1)]
    const choosePeriod = (period) => {
      emit('choose', period)
      emit('close')
    }
    const days = ref(['', ''])
    watch(() => props.value, (value) => (days.value = daysOf(value)), { immediate: true })
    const isWrong = computed(() => days.value.every(Boolean) && !isTime(days.value.join('~')))
    const setDay = (at, day) => {
      days.value = days.value.map((one, nth) => (nth === at ? day : one))
      if (days.value.every(Boolean) && !isWrong.value) {
        emit('choose', days.value.join('~'))
      }
    }
    const isFull = computed(() => props.value.length >= MOST_CHOSEN)
    const tick = (key) => emit('choose', props.value.includes(key) ? props.value.filter((one) => one !== key) : [...props.value, key])
    const records = computed(() => (props.filter.kind === 'link' ? props.value.filter((one) => one !== ME) : []))
    const within = ref(null)
    // A record that is taken off goes with its cross, which was pressed: the keys stay in the window.
    const setRecords = (ids) => {
      if (ids.length < records.value.length) {
        within.value.closest('[role=dialog]').focus()
      }
      emit('choose', ids.slice(0, MOST_CHOSEN))
    }
    const word = ref('')
    let said = '' // the word as it was chosen last: Enter says it, and the box once more as it loses the keys
    watch(() => props.value, (value) => {
      word.value = value
      said = value
    }, { immediate: true })
    const setWord = () => {
      const typed = word.value.trim()
      if (typed !== said) {
        said = typed
        emit('choose', typed)
      }
    }
    // However it is closed, a word that was typed counts, as every other choice did at once: a press beside the window takes it away
    // before its box has said that it was changed, and nobody hears what a closed window says.
    const close = () => {
      if (props.filter.kind === 'text') {
        setWord()
      }
      emit('close')
    }
    const linked = computed(() => ({ name: props.filter.id, model: props.filter.model })) // as a field of a record would be
    const isForMe = computed(() => props.filter.model === 'res.users')
    return { nothing, periods, choosePeriod, days, isWrong, setDay, isFull, tick, within, records, setRecords, word, setWord, close, linked, isForMe, ME, LONGEST_WORD, MOST_CHOSEN, t }
  },
}
</script>

<template>
  <DialogBox :title="filter.name" @close="close">
    <div ref="within" class="ds-window">
      <template v-if="filter.kind === 'date'">
        <div class="ds-ticks" role="group" :aria-label="filter.name">
          <button type="button" :class="{on: !value}" :aria-pressed="!value" @click="choosePeriod('')">{{ nothing }}</button>
          <button v-for="[period, words] in periods" :key="period" type="button" :class="{on: value === period}" :aria-pressed="value === period" @click="choosePeriod(period)">{{ words }}</button>
        </div>
        <div class="ds-days">
          <label><span>{{ t('From') }}</span><input type="date" class="f-input" :value="days[0]" @change="setDay(0, $event.target.value)"></label>
          <label><span>{{ t('to') }}</span><input type="date" class="f-input" :value="days[1]" @change="setDay(1, $event.target.value)"></label>
        </div>
        <p v-if="isWrong" class="ds-note" role="alert">{{ t('The first day has to come before the last one.') }}</p>
      </template>
      <template v-else-if="filter.kind === 'link'">
        <div class="ds-ticks" role="group" :aria-label="filter.name">
          <button type="button" :class="{on: !value.length}" :aria-pressed="!value.length" @click="$emit('choose', [])">{{ nothing }}</button>
          <button v-if="isForMe" type="button" :class="{on: value.includes(ME)}" :aria-pressed="value.includes(ME)" @click="$emit('choose', [ME])">{{ t('You') }}</button>
        </div>
        <Many2manyTags :field="linked" :model-value="records" @update:model-value="setRecords" />
      </template>
      <div v-else-if="filter.kind === 'choice'" class="ds-ticks" role="group" :aria-label="filter.name">
        <button type="button" :class="{on: !value.length}" :aria-pressed="!value.length" @click="$emit('choose', [])">{{ nothing }}</button>
        <button v-for="[key, words] in filter.choices" :key="key" type="button" :class="{on: value.includes(key)}" :aria-pressed="value.includes(key)" :disabled="isFull && !value.includes(key)" @click="tick(key)">{{ words }}</button>
      </div>
      <label v-else class="ds-word"><span>{{ t('Contains') }}</span><input v-model="word" v-focus type="text" class="f-input" :maxlength="LONGEST_WORD" @change="setWord" @keydown.enter.prevent="close"></label>
      <p v-if="filter.kind === 'text'" class="ds-note">{{ t('It stands in the address of the page.') }}</p>
      <p v-else-if="filter.kind !== 'date' && isFull" class="ds-note">{{ t('At most {0} can be chosen.', MOST_CHOSEN) }}</p>
    </div>
  </DialogBox>
</template>
