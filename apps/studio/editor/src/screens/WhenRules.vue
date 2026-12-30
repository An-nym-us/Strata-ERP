<script>
// Asks when the picked thing is shown, has to be filled in or can only be read (`attribute`): up to five rules about the record, all of
// which hold or one of which is enough. What comes of it stands below as a sentence, and always that it protects nothing.
import { computed, ref } from 'vue'

import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { givenForLife } from '@client/shared/for-life.js'
import { walk } from '@client/views/xml.js'
import PanelPick from '../kit/PanelPick.vue'
import PanelSwitch from '../kit/PanelSwitch.vue'
import { useSide } from '../kit/own-side.js'
import { appSays, whenWords } from './at-times.js'
import { whenAt } from './changes.js'
import { isKept } from './fields.js'
import { shippedOf } from './naming.js'
import RuleRows from './RuleRows.vue'
import { askedOn, ruleRows, screenRules } from './rules.js'

const TITLES = { invisible: () => t('When is it shown?'), required: () => t('When does it have to be filled in?'), readonly: () => t('When can it only be read?') }

// The field the first rule is about until another is chosen: where the record stands, as the bar at the top says it, else a choice.
function firstAsked(offered, arch) {
  const steps = arch.tag === 'form' ? walk(arch, ['field']).filter((node) => node.attrs.widget === 'statusbar').map((node) => node.attrs.name) : []
  const usual = offered.filter((field) => !isKept(field))
  return offered.find((field) => steps.includes(field.name)) || usual.find((field) => field.type === 'selection') || usual[0] || offered[0]
}

export default {
  name: 'WhenRules',
  components: { DialogBox, PanelPick, PanelSwitch, RuleRows },
  props: { attribute: String },
  // done: { rules, any, beside }, or null for no rules at all
  emits: ['close', 'done'],

  setup(props, { emit, expose }) {
    expose({})
    const screen = useSide()
    const { picked } = screen
    const { attribute } = givenForLife(props, 'attribute')
    const fields = screen.fieldsAt(picked)
    // The record the lines are in is the same for all of them.
    const offered = askedOn(fields).filter((field) => !picked.lines || field.name !== screen.fields[picked.lines].inverse)
    const now = whenAt(screen.wanted(), picked, attribute) || { rules: [], any: false, beside: true }
    const rows = ruleRows(now.rules, offered, screenRules)
    if (!now.rules.length && offered.length) {
      rows.add(firstAsked(offered, picked.lines ? { tag: 'list' } : screen.arch))
    }
    const any = ref(now.any)
    const app = appSays(screen, picked, attribute)
    const isBeside = ref(now.beside)
    const isTheSame = Boolean(shippedOf(screen, picked, attribute)) && !app // the app says yes or no for every record alike: what is chosen here takes its place

    const rules = computed(rows.made)
    const isWhole = computed(() => rules.value.every(Boolean))
    // Of a member that says what is so without it nothing is written.
    const made = computed(() => (rules.value.length ? { rules: rules.value, ...(any.value && rules.value.length > 1 ? { any: true } : {}), ...(isTheSame || (app && !isBeside.value) ? { beside: false } : {}) } : null))
    // What was typed and cannot be written into a screen, beside what is only missing.
    const isUnfit = computed(() => rows.lines.some((line, at) => !rules.value[at] && typeof line.typed === 'string' && line.typed.trim()))
    const words = computed(() => {
      if (!isWhole.value) {
        return isUnfit.value ? t('This cannot be asked: a text may have 200 letters and one kind of quotes, a number 15 digits.') : t('Something is missing in a condition.')
      }
      return made.value ? `${whenWords(screen, picked, attribute, made.value)}.` : t('Without a condition it is as the app has it.')
    })
    const done = () => isWhole.value && emit('done', made.value)
    const isColumn = attribute === 'invisible' && (screen.kind === 'list' || Boolean(picked.lines))
    return { title: TITLES[attribute](), rows, offered, any, app, isBeside, isWhole, words, wordsOf: (rule) => screenRules.rulesWords([rule], fields), done, isColumn, HOW_MANY: [['all', t('All of these')], ['any', t('One of these is enough')]], t }
  },
}
</script>

<template>
  <DialogBox :title="title" wide @close="$emit('close')">
    <template v-if="app"><p class="st-later">{{ app }}</p><PanelSwitch v-model="isBeside" :label="t('The rule of the app counts too')" /></template>
    <p v-if="!offered.length" class="st-warning">{{ t('There is nothing here that a condition could be about.') }}</p>
    <RuleRows :rows="rows" :words-of="wordsOf" />
    <PanelPick v-if="rows.lines.length > 1" class="st-how-many" :label="t('What has to hold')" :model-value="any ? 'any' : 'all'" :choices="HOW_MANY" @update:model-value="any = $event === 'any'" />
    <p class="st-deed st-when-said" aria-live="polite">{{ words }}</p>
    <p v-if="isColumn" class="st-hint">{{ t('The column stays. Its cell is empty where this does not hold.') }}</p>
    <p v-if="attribute === 'required'" class="st-hint">{{ t('It is asked for on this screen. Imports and other programs are not stopped.') }}</p>
    <p class="st-hint">{{ t('This only tidies the screen. It protects nothing: whoever may read the record can still find the value elsewhere. To keep something from people, use "Who sees it" or roles and rights.') }}</p>
    <template #foot>
      <button type="button" class="btn" @click="$emit('close')">{{ t('Cancel') }}</button>
      <button type="button" class="btn primary" :disabled="!isWhole" @click="done">{{ t('Done') }}</button>
    </template>
  </DialogBox>
</template>
