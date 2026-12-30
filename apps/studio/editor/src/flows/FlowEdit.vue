<script>
// The panel for what is picked: what the automation starts with, or one of its steps.
import { computed, ref } from 'vue'

import { nameOf, notify } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import Many2oneField from '@client/fields/Many2oneField.vue'
import PanelNumber from '../kit/PanelNumber.vue'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import PanelText from '../kit/PanelText.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import NewFilter from '../screens/NewFilter.vue'
import FlowField from './FlowField.vue'
import FlowFixed from './FlowFixed.vue'
import { useFieldValues } from './field-values.js'
import { MOST_FIELDS, MOST_RULES, MOST_TOLD } from './flow-changes.js'
import { fitsInto, isUnsaid, linksTo, readable, waysFor } from './flow-fields.js'
import { START, kindOf, onlyWords } from './flow-words.js'

const STARTS = [['made', t('is made')], ['changed', t('is changed')]]
const COUNTS = [['after', t('after today')], ['before', t('before today')]]
const COLLEAGUES = { model: 'res.users' }

export default {
  name: 'FlowEdit',
  components: { Many2oneField, FlowField, FlowFixed, NewFilter, PanelNumber, PanelPart, PanelPick, PanelText, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const board = useSide()
    const step = computed(() => board.step)
    const start = computed(() => (board.picked === 'start' ? board.flow.start : null))
    const kind = computed(() => (start.value ? START : step.value && kindOf(step.value)))
    const pairs = (fields) => fields.map((field) => [field.name, field.label])

    // ---- the start ----
    const setStart = (on) => board.sayStart(on === 'made' ? { on, field: undefined, from: undefined, to: undefined } : { on, field: '', from: null, to: null })
    const watched = computed(() => [['', t('Anything in it')], ...pairs(readable(board.own))])
    const watchedField = computed(() => (start.value?.field && board.own[start.value.field]) || null)

    // ---- rules, of the start or of a question ----
    const rules = computed(() => (start.value ? start.value.only : step.value?.if || []))
    const rulesSay = computed(() => onlyWords(rules.value, board.names))
    // A question nobody named goes by its rules (cardWords), so that its name never says rules it had before.
    const setRules = (conditions) => (start.value ? board.sayStart({ only: conditions }) : board.say({ if: conditions }))
    const rule = ({ conditions }) => {
      if (conditions.length > MOST_RULES) {
        notify(t('These are too many rules. Make fewer of them.'))
      } else {
        board.asking = ''
        setRules(conditions)
      }
    }

    // ---- the fields a step changes ----
    const { free, setValue, addField, dropField, wayFor, setWay, setFixed, setDays } = useFieldValues(board, step)

    // ---- who is told ----
    const people = computed(() => linksTo(board.own, 'res.users').filter((field) => !step.value.who.some((one) => one.field === field.name)))
    const personOf = (one) => ('user' in one ? nameOf('res.users', one.user) : board.fieldAt(one.field)?.label || t('a field that is not there'))
    const tellAlso = (one) => one && !step.value.who.some((other) => other.user && other.user === one.user) && board.say({ who: [...step.value.who, one] })
    const tellNot = (nth) => board.say({ who: step.value.who.toSpliced(nth, 1) })
    const word = ref('') // the field that is put into the text next
    const putIn = () => {
      const { text } = step.value
      board.say({ text: `${text}${text && !/\s$/u.test(text) ? ' ' : ''}{{${word.value}}}` })
      word.value = ''
    }

    // ---- who gets the email ----
    const contacts = computed(() => pairs(linksTo(board.own, 'res.partner')))
    const orChoose = (words, choices) => [['', words], ...choices]
    return { board, step, start, kind, STARTS, COUNTS, COLLEAGUES, setStart, watched, watchedField, rules, rulesSay, setRules, rule, free, setValue, addField, dropField, wayFor, setWay, setFixed, setDays, waysFor, isUnsaid, fitsInto, people, personOf, tellAlso, tellNot, word, putIn, contacts, orChoose, MOST_FIELDS, MOST_TOLD, t }
  },
}
</script>

<template>
  <p v-if="!kind" class="st-hint">{{ t('Click a card to change it.') }}</p>
  <template v-else>
    <h3 class="fl-kind" :style="{'--tone': `var(${kind.tone})`}"><i><StudioIcon :name="kind.icon" /></i>{{ kind.label }}</h3>
    <template v-if="start">
      <PanelPick :label="t('When one of these: {0}', board.names.records)" :model-value="start.on" :choices="STARTS" @update:model-value="setStart" />
      <template v-if="start.on === 'changed'">
        <PanelPick :label="t('What has to change')" listed :model-value="start.field" :choices="watched" @update:model-value="board.sayStart({field: $event, from: null, to: null})" />
        <template v-if="watchedField">
          <FlowFixed :key="`from ${start.field}`" :label="t('From')" :field="watchedField" :none="t('Anything')" :model-value="start.from" @update:model-value="board.sayStart({from: $event})" />
          <FlowFixed :key="`to ${start.field}`" :label="t('To')" :field="watchedField" :none="t('Anything')" :model-value="start.to" @update:model-value="board.sayStart({to: $event})" />
        </template>
      </template>
    </template>
    <PanelText v-if="step && step.do === 'ask'" :label="t('What is asked')" :most="200" :placeholder="t('Is it a large order?')" :model-value="step.name" @update:model-value="board.say({name: $event}, 'name')" />
    <PanelPart v-if="start || step.do === 'ask'" :title="start ? t('Only when') : t('When is it yes?')">
      <div v-if="rules.length" class="st-taken"><b>{{ rulesSay }}</b><button type="button" class="quiet st-button" :title="t('Take the rules away')" :aria-label="t('Take the rules away')" @click="setRules([])"><StudioIcon name="x" :size="13" /></button></div>
      <button type="button" class="st-button" @click="board.asking = 'rules'"><StudioIcon name="search" /><span>{{ rules.length ? t('Make other rules...') : start ? t('Only some of them...') : t('Say when...') }}</span></button>
    </PanelPart>
    <template v-if="step && step.do === 'set'">
      <section v-for="one in step.fields" :key="one.name" class="fl-value">
        <div class="st-taken"><b>{{ board.own[one.name]?.label || t('a field that is not there') }}</b><button type="button" class="quiet st-button" :title="t('Do not change this field')" :aria-label="t('Do not change this field')" @click="dropField(one.name)"><StudioIcon name="x" :size="13" /></button></div>
        <template v-if="board.own[one.name]">
          <PanelPick :label="t('It becomes')" listed :model-value="wayFor(one)" :choices="waysFor(board.own[one.name], board.own)" @update:model-value="setWay(one, $event)" />
          <FlowFixed v-if="wayFor(one) === 'is'" :field="board.own[one.name]" :model-value="one.value.is ?? null" @update:model-value="setFixed(one, $event)" />
          <FlowField v-else-if="wayFor(one) === 'field'" :model-value="one.value.field" :fits="(field) => fitsInto(board.own[one.name], field)" @update:model-value="setValue(one.name, {field: $event})" />
          <template v-else-if="wayFor(one) === 'today'">
            <PanelNumber :label="t('How many days')" :most="36500" :model-value="Math.abs(one.value.today)" @update:model-value="setDays(one, $event, one.value.today < 0)" />
            <PanelPick v-if="one.value.today" :label="t('Which way')" :model-value="one.value.today < 0 ? 'before' : 'after'" :choices="COUNTS" @update:model-value="setDays(one, Math.abs(one.value.today), $event === 'before')" />
          </template>
          <p v-if="isUnsaid(one.value)" class="st-warning">{{ t('Say what it becomes. Until then this cannot be tried or published.') }}</p>
        </template>
      </section>
      <select v-if="free.length && step.fields.length < MOST_FIELDS" class="st-more" :aria-label="t('Change a field')" @change="addField($event.target.value), $event.target.value = ''"><option value="">{{ step.fields.length ? t('Change another field...') : t('Which field changes?') }}</option><option v-for="field in free" :key="field.name" :value="field.name">{{ field.label }}</option></select>
    </template>
    <template v-if="step && step.do === 'tell'">
      <PanelPart :title="t('Who is told')">
        <div class="st-chips"><button v-for="(one, nth) in step.who" :key="nth" type="button" :title="t('Do not tell them')" @click="tellNot(nth)">{{ personOf(one) }}<StudioIcon name="x" :size="12" /></button></div>
        <template v-if="step.who.length < MOST_TOLD">
          <select v-if="people.length" class="st-more" :aria-label="t('Whoever the record names')" @change="tellAlso({field: $event.target.value}), $event.target.value = ''"><option value="">{{ t('Whoever the record names as...') }}</option><option v-for="field in people" :key="field.name" :value="field.name">{{ field.label }}</option></select>
          <Many2oneField :field="COLLEAGUES" :model-value="null" :placeholder="t('Or always the same colleague')" @update:model-value="tellAlso($event && {user: $event.id})" />
        </template>
      </PanelPart>
      <PanelText :label="t('What they are told')" long :most="1000" :placeholder="t('Please call them today.')" :model-value="step.text" @update:model-value="board.say({text: $event}, 'text')" />
      <PanelPart :title="t('Something of the record')" folded>
        <FlowField v-model="word" />
        <button type="button" class="st-button" :disabled="!word" @click="putIn"><StudioIcon name="plus" /><span>{{ t('Put it into the text') }}</span></button>
      </PanelPart>
    </template>
    <template v-if="step && step.do === 'email'">
      <PanelPick v-if="contacts.length" :label="t('Who gets it')" listed :model-value="step.to.field" :choices="orChoose(t('Choose a contact'), contacts)" @update:model-value="board.say({to: {field: $event}})" />
      <p v-else class="st-warning">{{ t('Such records name no contact, so no email can be sent from them.') }}</p>
      <PanelPick v-if="board.offer.templates.length" :label="t('Which email')" listed :model-value="step.template || ''" :choices="orChoose(t('Choose an email'), board.offer.templates.map((one) => [one.id, one.name]))" @update:model-value="board.say({template: Number($event)})" />
      <p v-else class="st-warning">{{ t('There is no ready email for such records yet. Write one in the settings, under Email Texts.') }}</p>
    </template>
    <p v-if="step && step.do === 'stop'" class="st-hint">{{ t('Everything ends here for this record.') }}</p>
    <footer v-if="step" class="st-acts"><button type="button" class="st-button" :title="t('Move it up (Alt and the arrow up)')" :aria-label="t('Move it up')" @click="board.shift(false)"><StudioIcon name="up" /></button><button type="button" class="st-button" :title="t('Move it down (Alt and the arrow down)')" :aria-label="t('Move it down')" @click="board.shift(true)"><StudioIcon name="down" /></button><button type="button" class="st-button" @click="board.takeOff()"><StudioIcon name="trash" /><b>{{ t('Take it out') }}</b></button></footer>
    <NewFilter v-if="board.asking === 'rules'" :model="board.model" :title="start ? t('Which records?') : t('When is it yes?')" unnamed undated :go="t('Use these rules')" @close="board.asking = ''" @add="rule" />
  </template>
</template>
