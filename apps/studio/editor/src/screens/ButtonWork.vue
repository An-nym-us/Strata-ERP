<script>
// Asks what a button is to do: open a screen, show what belongs to the record that is open, print it, or get a letter about it ready.
// `work`: what it does now, none for a new one, which is given its words here as well. Everything offered is there for whoever
// arranges: screens by the menus they know, documents by the names the Print menu has for them. What cannot be done here is not
// offered; why it cannot stands under "More".
import { computed, onMounted, ref, watch } from 'vue'

import { attempt } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { finds } from '../kit/finding.js'
import { useSide } from '../kit/own-side.js'
import { countedFor, documentFor, offerFor, textFor } from './buttons.js'

export default {
  name: 'ButtonWork',
  directives: { focus },
  components: { DialogBox, PanelPart, PanelPick, StudioIcon },
  props: { work: { type: Object, default: null } },
  // done: { work, label }
  emits: ['close', 'done'],

  setup(props, { emit, expose }) {
    expose({})
    const screen = useSide()
    const worksNow = () => props.work // as it is when the window opens
    const does = ref(worksNow()?.does || 'open')
    const offer = ref(null) // the screen it opens, or the document it prints
    const field = ref('')
    const words = ref('')
    const find = ref('')
    const isReady = ref(false)
    const isNamed = ref(false) // it is known what the links of the chosen screen are called

    const canLink = computed(() => screen.offers.some((one) => one.links.length))
    const WHY_NOT = { mail: t('the app for letters is not there.'), messages: t('this form does not show the messages, where a letter is written.') }
    // Every kind of work: its icon, its name, what it is in a few words, and why it cannot be done here, '' where it can.
    const everyKind = computed(() => [
      ['open', 'form', t('Open a screen'), t('With everything there is on it.'), ''],
      ['linked', 'link', t('Show what belongs to it'), t('Only what is linked to the one on the screen.'), canLink.value ? '' : t('nothing in the menus is linked to these records.')],
      ['prints', 'words', t('Print'), t('The one on the screen, as a document.'), screen.printable.length ? '' : t('there is no document for these records.')],
      ['letter', 'mail', t('Write a letter'), t('It is ready to be read and sent.'), WHY_NOT[screen.letters] || (screen.texts.length ? '' : t('there is no ready-made text for these records.'))],
    ])
    const kinds = computed(() => everyKind.value.filter(([, , , , why]) => !why))
    const others = computed(() => everyKind.value.filter(([, , , , why]) => why).map(([, , title, , why]) => `${title}: ${why}`))
    const ASKS = {
      screen: { find: t('Find a screen'), none: t('No screen is called that.'), choose: t('Choose a screen.'), note: t('Everybody sees only what they may see.') },
      prints: { find: t('Find a document'), none: t('No document is called that.'), choose: t('Choose a document.'), note: t('Everybody sees only what they may see.') },
      letter: { find: t('Find a text'), none: t('No text is called that.'), choose: t('Choose the text it begins with.'), note: t('Nothing is sent before somebody has read it and presses Send.') },
    }
    const asks = computed(() => ASKS[does.value] || ASKS.screen)
    const offered = computed(() => ({ prints: screen.printable, letter: screen.texts })[does.value] || screen.offers.filter((one) => does.value === 'open' || one.links.length))
    const listed = computed(() => offered.value.filter((one) => finds(find.value, one.name)))
    // What goes with a letter: the number of the document in its list, as a list of choices says it; '' for none.
    const along = ref('')
    const alongs = computed(() => (does.value === 'letter' && screen.printable.length ? [['', t('Nothing')], ...screen.printable.map((one, at) => [String(at), one.name])] : []))
    const choose = (one) => {
      offer.value = one
      field.value = one?.links?.[0] || ''
    }
    const chosenBy = (work) => ({ prints: () => documentFor(work, screen), letter: () => textFor(work, screen) })[work.does]?.() || offerFor(work, screen.offers)
    onMounted(async () => {
      await attempt(screen.learnOffers)
      const isKind = kinds.value.some(([kind]) => kind === does.value) // another is not offered, and could not be left
      does.value = isKind ? does.value : 'open'
      isReady.value = true
      choose(worksNow() && isKind ? chosenBy(worksNow()) : null)
      field.value = worksNow()?.field || field.value
      const document = worksNow() && documentFor(worksNow(), screen)
      along.value = document ? String(screen.printable.indexOf(document)) : ''
    })
    watch(does, () => offered.value.includes(offer.value) || choose(null))
    watch([does, offer], async ([kind, one]) => {
      const isKnown = kind !== 'linked' || !one
      isNamed.value = isKnown
      if (!isKnown) {
        await attempt(() => screen.learnLabels(one.model))
        if (one === offer.value) {
          isNamed.value = true
        }
      }
    })
    const links = computed(() => (does.value === 'linked' && offer.value && isNamed.value ? offer.value.links.map((name) => [name, screen.labels[offer.value.model]?.[name] || name]) : []))
    const WORKS = {
      open: (one) => ({ action: one.action }),
      linked: (one) => ({ action: one.action, field: field.value }),
      prints: (one) => ({ document: one.key }),
      letter: (one) => ({ text: one.key, ...(along.value ? { document: screen.printable[Number(along.value)].key } : {}) }),
    }
    const workOf = (one) => ({ does: does.value, ...WORKS[does.value](one) })
    const made = computed(() => (offer.value && isNamed.value && offered.value.includes(offer.value) ? workOf(offer.value) : null))
    const deed = computed(() => (made.value ? screen.deed({ tag: 'button', ...made.value }) : ''))
    // Only the button the engine makes by itself says how many there are.
    const isNumberless = computed(() => made.value?.does === 'linked' && !countedFor(made.value, screen))
    const usualWords = computed(() => offer.value?.label || offer.value?.name || '')
    const done = () => made.value && emit('done', { work: made.value, label: words.value.trim() || usualWords.value.slice(0, 60) })
    return { does, offer, field, words, find, isReady, asks, canLink, kinds, others, listed, along, alongs, choose, links, made, deed, isNumberless, usualWords, done, t }
  },
}
</script>

<template>
  <DialogBox :title="t('What should the button do?')" @close="$emit('close')">
    <p v-if="!isReady" class="st-hint">{{ t('Cooking...') }}</p>
    <div v-else class="st-picker">
      <div v-if="kinds.length > 1" class="st-works" role="group" :aria-label="t('What should the button do?')"><button v-for="[key, icon, title, hint] in kinds" :key="key" type="button" :class="{on: key === does}" :aria-pressed="key === does" @click="does = key">
        <StudioIcon :name="icon" :size="24" /><b>{{ title }}</b><small>{{ hint }}</small></button></div>
      <label class="st-find"><StudioIcon name="search" /><input v-model="find" v-focus type="text" :placeholder="asks.find"></label>
      <p v-if="!listed.length" class="st-hint">{{ find ? asks.none : t('There is no screen to open.') }}</p>
      <div class="st-offers"><button v-for="one in listed" :key="one.key || one.action" type="button" class="st-choice" :class="{on: one === offer}" :aria-pressed="one === offer" @click="choose(one)"><StudioIcon :name="one === offer ? 'tick' : 'form'" />{{ one.name }}</button></div>
      <PanelPick v-if="links.length > 1" v-model="field" :label="t('Linked by')" :choices="links" listed />
      <PanelPick v-if="alongs.length" v-model="along" :label="t('Goes with it')" :choices="alongs" listed />
      <label v-if="!work" class="st-row"><span class="st-label">{{ t('Words on the button') }}</span><input v-model="words" type="text" maxlength="60" :placeholder="usualWords"></label>
      <p class="st-deed" aria-live="polite">{{ deed ? `${deed} ${asks.note}` : asks.choose }}</p>
      <p v-if="isNumberless" class="st-hint">{{ t('Without a number.') }}</p>
      <PanelPart v-if="others.length" :title="t('More')" folded><p v-for="line in others" :key="line" class="st-hint">{{ line }}</p></PanelPart>
    </div>
    <template #foot>
      <button type="button" class="btn" @click="$emit('close')">{{ t('Cancel') }}</button>
      <button type="button" class="btn primary" :disabled="!made" @click="done">{{ work ? t('Change it') : t('Add') }}</button>
    </template>
  </DialogBox>
</template>
