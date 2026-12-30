<script>
// Asks what an entry of a menu is to do: open a screen, open one with rules of its own, or hold others. `line`: the entry that is
// there already and is to do something else; none for a new one, which is given its name here as well.
import { computed, ref } from 'vue'

import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { finds } from '../kit/finding.js'
import { useSide } from '../kit/own-side.js'
import NewFilter from '../screens/NewFilter.vue'

export default {
  name: 'EntryWork',
  directives: { focus },
  components: { DialogBox, NewFilter, StudioIcon },
  props: { line: { type: Object, default: null }, inGroup: Boolean }, // inGroup: it stands under another, where none can that holds others
  // done: { label, opens }
  emits: ['close', 'done'],

  setup(props, { emit, expose }) {
    expose({})
    const side = useSide()
    const opensNow = () => props.line?.entry.opens || { kind: 'screen' }
    const kind = ref(opensNow().kind)
    const offer = ref(side.offers.find((one) => one.action === opensNow().action) || null)
    const words = ref('')
    const find = ref('')
    const isRuling = ref(false) // the rules are asked for, over this window
    const kinds = computed(() => [
      ['screen', 'form', t('Open a screen'), t('With everything there is on it.')],
      ['records', 'search', t('Open some records of it'), t('Only those your rules let through.')],
      ...(props.line || props.inGroup ? [] : [['group', 'menu', t('Hold other entries'), t('It drops down when it is clicked.')]]),
    ])
    const listed = computed(() => side.offers.filter((one) => (kind.value === 'screen' || one.rules) && finds(find.value, one.name)))
    const choose = (key) => {
      kind.value = key
      offer.value = key === 'records' && !offer.value?.rules ? null : offer.value
    }
    const isWhole = computed(() => (kind.value === 'group' ? Boolean(words.value.trim()) : Boolean(offer.value)))
    const done = (label, opens) => emit('done', { label: words.value.trim() || label, opens: { kind: kind.value, ...opens } })
    const goOn = () => {
      if (!isWhole.value) {
        return
      }
      if (kind.value === 'records') {
        isRuling.value = true
      } else {
        done(offer.value?.label, kind.value === 'screen' ? { action: offer.value.action } : {})
      }
    }
    const whoSees = computed(() =>
      (kind.value === 'records'
        ? t('Everybody sees only the records they may see. Whoever may not see something your rules ask about does not find the entry in their menu.')
        : t('Everybody sees only what they may see.')),
    )
    // Without a name of its own it is called what its rules say.
    const withRules = ({ label, conditions }) => done(label, { action: offer.value.action, conditions })
    return { kind, offer, words, find, isRuling, kinds, listed, choose, isWhole, goOn, whoSees, withRules, t }
  },
}
</script>

<template>
  <DialogBox :title="t('What should the entry do?')" @close="$emit('close')">
    <div class="st-picker">
      <div class="st-works" role="group" :aria-label="t('What should the entry do?')"><button v-for="[key, icon, title, hint] in kinds" :key="key" type="button" :class="{on: key === kind}" :aria-pressed="key === kind" @click="choose(key)">
        <StudioIcon :name="icon" :size="24" /><b>{{ title }}</b><small>{{ hint }}</small></button></div>
      <template v-if="kind !== 'group'">
        <p class="st-deed">{{ whoSees }}</p>
        <label class="st-find"><StudioIcon name="search" /><input v-model="find" v-focus type="text" :placeholder="t('Find a screen')"></label>
        <p v-if="!listed.length" class="st-hint">{{ find ? t('No screen is called that.') : t('There is no screen to open.') }}</p>
        <div class="st-offers"><button v-for="one in listed" :key="one.action" type="button" class="st-choice" :class="{on: one === offer}" :aria-pressed="one === offer" @click="offer = one"><StudioIcon :name="one === offer ? 'tick' : 'form'" />{{ one.name }}</button></div>
      </template>
      <label v-if="!line" class="st-row"><span class="st-label">{{ t('Name in the menu') }}</span><input v-model="words" type="text" maxlength="60" :placeholder="offer && kind === 'screen' ? offer.label : ''" @keydown.enter="goOn"></label>
    </div>
    <NewFilter v-if="isRuling" :model="offer.model" :title="t('Which records?')" unnamed :go="line ? t('Change it') : t('Add')" @close="isRuling = false" @add="withRules" />
    <template #foot>
      <button type="button" class="btn" @click="$emit('close')">{{ t('Cancel') }}</button>
      <button type="button" class="btn primary" :disabled="!isWhole" @click="goOn">{{ kind === 'records' ? t('Next') : line ? t('Change it') : t('Add') }}</button>
    </template>
  </DialogBox>
</template>
