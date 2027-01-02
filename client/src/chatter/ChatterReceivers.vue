<script>
// Who a comment goes to by email besides the followers: the people the server names for the record, with the reason why
// each is offered, other contacts, and addresses typed in. Nobody is chosen for the writer who was not part of the
// conversation before. `letter` is the text being written, kept by the chatter: { to, subject, ... }; `change(letter, changes)`
// is how the chatter lets it be changed, also one written before and also once this part is off the screen: an event would be lost then.
import { computed } from 'vue'

import { addReceiver, addressIn, sameReceiver } from './chatter.js'
import { attachDocument, chooseReceiver, useReadyText } from './letters.js'
import { t } from '../shared/texts.js'
import { useMatches } from '../shared/matches.js'
import MatchList from '../shared/MatchList.vue'
import FieldMenu from '../charts/FieldMenu.vue'

export default {
  name: 'ChatterReceivers',
  components: { MatchList, FieldMenu },
  props: { record: Object, letter: Object, change: Function, offers: Object, about: String },

  setup(props, { expose }) {
    expose({})
    const offered = computed(() => [...props.offers.people, ...props.letter.to.filter((one) => !props.offers.people.some((other) => sameReceiver(one, other)))])
    const chosen = (one) => props.letter.to.some((other) => sameReceiver(one, other))
    const turn = (one) => {
      if (chosen(one)) {
        props.change(props.letter, { to: props.letter.to.filter((other) => !sameReceiver(one, other)) })
      } else {
        chooseReceiver(props.letter, props.change, one)
      }
    }
    const matches = useMatches(() => 'res.partner', () => props.letter.to.map((one) => one.id).filter(Boolean), () => [['email', '!=', false]])
    const add = (one) => {
      props.change(props.letter, { to: addReceiver(props.letter.to, one) })
      matches.state.typed = ''
      matches.state.open = false
    }
    const typing = (event) => {
      matches.state.typed = event.target.value
      if (props.offers.contacts) {
        matches.state.open = Boolean(matches.state.typed.trim())
        matches.ask()
      }
    }
    const pick = ([id, name]) => add({ id, name, email: '', reason: 'added' })
    // An address typed whole is taken as it is, whatever contacts are still offered for it.
    const enter = (event) => {
      const address = addressIn(matches.state.typed)
      if (address) {
        event.preventDefault()
        event.stopPropagation()
        add({ id: 0, name: address, email: address, reason: 'added' })
      } else {
        matches.enter(event, pick)
      }
    }
    const leave = () => {
      const address = addressIn(matches.state.typed)
      return address ? add({ id: 0, name: address, email: address, reason: 'added' }) : matches.hide()
    }
    const why = (one) => ({ customer: t('The customer of this record'), 'took part': t('Took part in this conversation'), added: t('Added by you') })[one.reason]
    const useText = (id) => useReadyText(props.record, props.letter, props.change, id)
    const attach = (one) => attachDocument(props.record, props.letter, props.change, one.id)
    const subject = computed({
      get: () => props.letter.subject,
      set: (text) => props.change(props.letter, { subject: text }),
    })
    const texts = computed(() => (props.offers.texts || []).map((one) => ({ name: String(one.id), label: one.name })))
    const words = computed(() => (props.offers.contacts ? t('Contact or address') : t('Address')))
    return { attach, subject, texts, useText, offered, chosen, turn, matches: matches.state, typing, pick, enter, leave, escape: matches.escape, move: matches.move, why, words, t }
  },
}
</script>

<template>
  <div class="receivers">
    <div class="receivers-row">
      <span class="receivers-title"><svg viewBox="0 0 16 16" aria-hidden="true"><path d="M1.5 3.5h13v9h-13zM1.5 4l6.500 5 6.500-5" /></svg>{{ t('By email to') }}</span>
      <button v-for="one in offered" :key="one.id || one.email" class="receiver" :class="{on: chosen(one)}" type="button" :aria-pressed="chosen(one)" :title="[why(one), one.email].filter(Boolean).join(' · ')" @click="turn(one)"><span class="receiver-mark" aria-hidden="true" />{{ one.name }}</button>
      <span class="receiver-add rel">
        <input type="text" class="f-input" :value="matches.typed" :placeholder="`+ ${words}`" :aria-label="words" @input="typing" @blur="leave" @keydown.enter="enter" @keydown.down.prevent="move(1)" @keydown.up.prevent="move(-1)" @keydown.esc="escape">
        <MatchList v-if="matches.open && matches.found.length" :matches="matches" @pick="pick" />
      </span>
      <button v-for="one in record.documents" :key="one.id" class="btn quiet receivers-print" type="button" :title="t('Attach {0} as a PDF', one.name)" @click="attach(one)">+ {{ one.name }}</button>
      <FieldMenu v-if="texts.length" class="receivers-texts" :options="texts" @pick="useText">{{ t('Ready-made text') }} ▾</FieldMenu>
    </div>
    <transition name="unfold">
      <div v-if="letter.to.length && (letter.text.trim() || letter.files.length || letter.subject)" class="receivers-letter">
        <input v-model="subject" type="text" class="f-input" :placeholder="t('Subject: {0}', about)" :aria-label="t('Subject')">
        <p class="muted receivers-from">{{ t('From {0}', offers.from) }}</p>
      </div>
    </transition>
  </div>
</template>
