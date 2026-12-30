<script>
// Asks what a button is to do: open a screen, or what belongs to the record that is open. `work`: what it does now, none for a new
// one, which is given its words here as well. Everything offered is there for whoever arranges, by the menus they know.
import { computed, onMounted, ref, watch } from 'vue'

import { attempt } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import PanelPick from '../kit/PanelPick.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { finds } from '../kit/finding.js'
import { useSide } from '../kit/own-side.js'
import { offerFor } from './buttons.js'

export default {
  name: 'ButtonWork',
  directives: { focus },
  components: { DialogBox, PanelPick, StudioIcon },
  props: { work: { type: Object, default: null } },
  // done: { work, label }
  emits: ['close', 'done'],

  setup(props, { emit, expose }) {
    expose({})
    const screen = useSide()
    const worksNow = () => props.work // as it is when the window opens
    const does = ref(worksNow()?.does || 'open')
    const offer = ref(null)
    const field = ref('')
    const words = ref('')
    const find = ref('')
    const isReady = ref(false)
    const isNamed = ref(false) // it is known what the links of the chosen screen are called

    const isOffered = (one) => does.value === 'open' || one.links.length > 0
    const canLink = computed(() => screen.offers.some((one) => one.links.length))
    const listed = computed(() => screen.offers.filter((one) => isOffered(one) && finds(find.value, one.name)))
    const choose = (one) => {
      offer.value = one
      field.value = one?.links[0] || ''
    }
    onMounted(async () => {
      await attempt(screen.learnOffers)
      does.value = canLink.value ? does.value : 'open' // the other kind is not offered, and could not be left
      isReady.value = true
      choose(worksNow() && offerFor(worksNow(), screen.offers))
      field.value = worksNow()?.field || field.value
    })
    watch(does, () => offer.value && !isOffered(offer.value) && choose(null))
    watch([does, offer], async ([kind, one]) => {
      const isKnown = kind === 'open' || !one
      isNamed.value = isKnown
      if (!isKnown) {
        await attempt(() => screen.learnLabels(one.model))
        if (one === offer.value) {
          isNamed.value = true
        }
      }
    })
    const links = computed(() => (does.value === 'linked' && offer.value && isNamed.value ? offer.value.links.map((name) => [name, screen.labels[offer.value.model]?.[name] || name]) : []))
    const made = computed(() => (offer.value && isNamed.value ? { does: does.value, action: offer.value.action, ...(does.value === 'linked' ? { field: field.value } : {}) } : null))
    const deed = computed(() => (made.value ? screen.deed({ tag: 'button', ...made.value }) : ''))
    const done = () => made.value && emit('done', { work: made.value, label: words.value.trim() || offer.value.label.slice(0, 60) })
    const KINDS = [['open', 'form', t('Open a screen'), t('With everything there is on it.')], ['linked', 'link', t('Open what belongs to it'), t('Only what is linked to the one on the screen.')]]
    return { does, offer, field, words, find, isReady, canLink, listed, choose, links, made, deed, done, KINDS, t }
  },
}
</script>

<template>
  <DialogBox :title="t('What should the button do?')" @close="$emit('close')">
    <p v-if="!isReady" class="st-hint">{{ t('Cooking...') }}</p>
    <div v-else class="st-picker">
      <div v-if="canLink" class="st-works" role="group" :aria-label="t('What should the button do?')"><button v-for="[key, icon, title, hint] in KINDS" :key="key" type="button" :class="{on: key === does}" :aria-pressed="key === does" @click="does = key">
        <StudioIcon :name="icon" :size="24" /><b>{{ title }}</b><small>{{ hint }}</small></button></div>
      <label class="st-find"><StudioIcon name="search" /><input v-model="find" v-focus type="text" :placeholder="t('Find a screen')"></label>
      <p v-if="!listed.length" class="st-hint">{{ find ? t('No screen is called that.') : t('There is no screen to open.') }}</p>
      <div class="st-offers"><button v-for="one in listed" :key="one.action" type="button" class="st-choice" :class="{on: one === offer}" :aria-pressed="one === offer" @click="choose(one)"><StudioIcon :name="one === offer ? 'tick' : 'form'" />{{ one.name }}</button></div>
      <PanelPick v-if="links.length > 1" v-model="field" :label="t('Linked by')" :choices="links" listed />
      <label v-if="!work" class="st-row"><span class="st-label">{{ t('Words on the button') }}</span><input v-model="words" type="text" maxlength="60" :placeholder="offer ? offer.label : ''"></label>
      <p class="st-deed" aria-live="polite">{{ deed ? `${deed} ${t('Everybody sees only what they may see.')}` : t('Choose a screen.') }}</p>
    </div>
    <template #foot>
      <button type="button" class="btn" @click="$emit('close')">{{ t('Cancel') }}</button>
      <button type="button" class="btn primary" :disabled="!made" @click="done">{{ work ? t('Change it') : t('Add') }}</button>
    </template>
  </DialogBox>
</template>
