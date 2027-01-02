<script>
// The frame of Studio: the bar with undo, preview, history and publishing, the thing that is worked on, and the panel beside
// it. What is worked on is a side's (kit.js); the frame knows none of them by name. The address keeps the side and the thing:
// #/screens/12.
import { computed, onBeforeUnmount, onMounted, ref, shallowRef, watch, watchEffect } from 'vue'

import { session } from '@client/server/api.js'
import { untilGiven } from '@client/shared/in-turn.js'
import { answer, attempt, begin, notify, setTheme, state, sure } from '@client/shared/store.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { t } from '@client/shared/texts.js'
import HelpDialog from './HelpDialog.vue'
import HistoryDialog from './HistoryDialog.vue'
import MadeHere from './MadeHere.vue'
import PublishDialog from './PublishDialog.vue'
import StudioBar from './StudioBar.vue'
import TourStrip from './TourStrip.vue'
import StudioIcon from './kit/StudioIcon.vue'
import { useFolding } from './kit/folding.js'
import { giveSide } from './kit/own-side.js'
import { readSides, startSide } from './sides.js'
import { focus } from '@client/shared/focus.js'
import { useTour } from './tour.js'
import { forgetPlace, placeBefore } from './way-back.js'

// What is kept, undone and published together on a side: its draft, or that and another one beside it (kit/pair.js).
const draftsOf = (side) => side.drafts || side.draft

// Where in the address a thing of the side `key` stands; without one, the side itself.
const hashOf = (key, thing) => `#/${key}${thing ? `/${encodeURIComponent(thing)}` : ''}`

export default {
  name: 'StudioFrame',
  directives: { focus },
  components: { DialogBox, HelpDialog, HistoryDialog, MadeHere, PublishDialog, StudioBar, StudioIcon, TourStrip },

  setup(_props, { expose }) {
    expose({})
    const sides = shallowRef([])
    const current = ref('') // the key of the side that is open
    const side = shallowRef(null)
    giveSide(() => side.value)
    const ready = ref(false)
    const opening = ref(false)
    const dialog = ref('')
    const device = ref('desktop')
    const canvas = ref(null)
    const { folded, fresh, showPicked } = useFolding(canvas, () => side.value)
    const foldTip = computed(() => (folded.value ? t('Open the panel') : t('Fold the panel away')))
    const problem = ref('')
    const open = computed(() => Boolean(side.value && side.value.address && side.value.draft.ready && !opening.value))
    const tab = computed(() => side.value && side.value.tabs.find((one) => one.key === side.value.tab))
    const isAsked = computed(() => Boolean(dialog.value || state.question || side.value?.question)) // a window or a menu is open
    const tour = useTour({ openSide: () => side.value, isOpen: () => open.value, isAway: () => isAsked.value || side.value.looking || draftsOf(side.value).elsewhere })

    // Everything done so far is with the server, also what was changed while the rest was on its way; false when it does not
    // take it.
    async function keepAll() {
      if (!side.value) {
        return true
      }
      const [draft, { settled = () => null }] = [draftsOf(side.value), side.value]
      await untilGiven(async () => {
        const known = settled()
        await known
        await draft.keep()
        return settled() === known
      })
      return !draft.waiting
    }

    // The bar and the work place are for `one` from now on, with its side where that is made already. A dialog that was opened
    // over what was there before goes: it would show, and publish, another thing.
    const turnTo = (one) => {
      dialog.value = ''
      current.value = one.key
      side.value = one.side
      if (side.value) {
        side.value.askPick = () => (dialog.value = 'pick')
      }
    }
    const showAround = () => {
      dialog.value = ''
      side.value.looking = false
      tour.start()
    }
    // The browser's tab is called as what is open, also once that has another name or is gone.
    watchEffect(() => {
      if (!opening.value) {
        document.title = side.value?.title ? `${side.value.title} · Studio` : 'Studio'
      }
    })
    // What is deleted in the window to choose in is gone from the address as well, and back where that failed. Outside of it the sides lead
    // to that window by changing the address themselves, which would do nothing if it was changed here before.
    watch(
      () => side.value?.address,
      (address) => {
        if (dialog.value === 'pick' && !opening.value) {
          history.replaceState(null, '', hashOf(current.value, address))
        }
      },
      { flush: 'sync' }, // while it is still known whether something is being opened
    )
    // The parts of the address; one that was cut off within a letter has none.
    const partsOf = (address) => {
      try {
        return address.split('/').map(decodeURIComponent)
      } catch {
        return []
      }
    }
    // Goes where the address says; without a thing in it the side asks which one.
    async function goToAddress() {
      const [, key, thing] = partsOf(location.hash)
      const one = sides.value.find((known) => known.key === key) || sides.value[0]
      if (!one) {
        return
      }
      const from = side.value && side.value.address && hashOf(current.value, side.value.address)
      if (from === location.hash) {
        return
      }
      dialog.value = ''
      if (!(await keepAll())) {
        history.replaceState(null, '', from) // what is not kept would be lost
        notify(t('Your last changes could not be kept, so this stays open. Undo them, or try again in a moment.'))
        return
      }
      opening.value = true
      turnTo(one)
      await attempt(() => startSide(one))
      turnTo(one)
      if (side.value && thing && (side.value.address !== thing || !side.value.draft.ready)) {
        problem.value = ''
        try {
          await side.value.open(thing)
        } catch (failure) {
          problem.value = failure.message
          dialog.value = 'pick'
        }
      } else if (side.value && !thing) {
        dialog.value = 'pick'
      }
      opening.value = false
    }
    // One after the other, and only to the last place asked for.
    let following = Promise.resolve()
    const follow = () => (following = following.then(goToAddress).catch((failure) => notify(failure.message)))
    const go = (key, thing = '') => {
      const next = hashOf(key, thing)
      if (next !== location.hash) {
        location.hash = next
        return null
      }
      return follow()
    }
    const goSide = (one) => go(one.key, one.side ? one.side.address : '')
    const chosen = (thing) => {
      dialog.value = ''
      go(current.value, thing)
    }
    // To one of all things that were made here: "screens/47.list".
    const openMade = (opens) => {
      dialog.value = ''
      go(...opens.split('/'))
    }
    // One step back or on again. A change that is still on its way is done first: it is the one that is undone, unless it was refused.
    const step = async (way) => {
      const { pending, settled } = side.value
      const drafts = draftsOf(side.value)
      if (!pending || (await settled()) !== false) {
        drafts[way]()
      }
    }

    // A window has its own keys, one of a side as well: Delete in it must not take away what is picked behind it.
    const isInWindow = (event) => isAsked.value || event.target.closest('.dialog')
    function onKey(event) {
      const control = event.target.closest('select, input:is([type=checkbox], [type=radio], [type=range], [type=color])') // has keys of its own, but nothing to undo
      const typing = !control && event.target.closest('input, textarea, [contenteditable]')
      if (!open.value || isInWindow(event)) {
        return
      }
      if (side.value.looking && event.key === 'Escape') {
        event.preventDefault()
        side.value.looking = false
        return
      }
      if (typing) {
        return
      }
      const letter = event.key.toLowerCase()
      const steps = (event.ctrlKey || event.metaKey) && (letter === 'z' || letter === 'y')
      if (control && !steps) {
        return
      }
      if (steps) {
        event.preventDefault()
        step(letter === 'y' || event.shiftKey ? 'redo' : 'undo')
      } else if (event.key === '?') {
        event.preventDefault()
        dialog.value = 'help'
      } else if (!side.value.looking && side.value.key(event)) {
        event.preventDefault()
      }
    }
    const countIn = (which) => attempt(() => draftsOf(side.value)[which]())
    // Something typed in the panel of a side, also of one that is not open now, that nobody kept.
    const hasUnkept = () => sides.value.some((one) => one.side?.unkept?.())
    // The draft is on its way to the server a moment after each change: leaving within that moment asks first.
    const onLeave = (event) => {
      const { pending } = side.value || {}
      const draft = side.value && draftsOf(side.value)
      const isWaiting = Boolean(draft?.waiting)
      if (isWaiting) {
        draft.keep()
      }
      if (isWaiting || pending || hasUnkept()) {
        event.preventDefault()
      }
    }
    const leave = async () => {
      if ((await keepAll()) && (!hasUnkept() || (await sure(t('Leave all the same? Something you typed is not kept yet, or a picture is still on its way, and is gone then. "Keep" beside what you typed keeps it.'), t('Leave'))))) {
        removeEventListener('beforeunload', onLeave) // it was asked just now
        location.href = placeBefore()
      }
    }
    onMounted(async () => {
      if (!location.hash) {
        forgetPlace() // opened from a menu, not from a screen
      }
      setTheme(session.theme)
      addEventListener('hashchange', follow)
      addEventListener('keydown', onKey)
      addEventListener('beforeunload', onLeave)
      try {
        await begin()
        if (session.user) {
          sides.value = await readSides()
          ready.value = true
          await follow()
        }
      } catch (failure) {
        problem.value = failure.message
      }
      ready.value = true
    })
    onBeforeUnmount(() => {
      removeEventListener('hashchange', follow)
      removeEventListener('keydown', onKey)
      removeEventListener('beforeunload', onLeave)
    })
    return { session, state, answer, sides, current, side, ready, open, opening, dialog, device, canvas, folded, foldTip, fresh, showPicked, isAsked, tour, showAround, tab, problem, goSide, chosen, openMade, leave, step, countIn, draftsOf, t }
  },
}
</script>

<template>
  <div class="st-frame">
    <div v-if="state.message" class="message" :class="state.message.kind" role="status">{{ state.message.text }}<button v-if="state.message.undo" type="button" class="message-undo" @click="answer('undo')">{{ t('Undo') }}</button></div>
    <div v-if="!ready" class="st-empty">{{ t('Cooking...') }}</div>
    <div v-else-if="!session.user" class="st-empty"><b>{{ t('Log in to use Studio') }}</b><a class="btn primary" href="/">{{ t('Log in') }}</a></div>
    <div v-else-if="!sides.length" class="st-empty"><b>{{ problem || t('There is nothing here you may arrange.') }}</b><a class="btn" href="/">{{ t('Back') }}</a></div>
    <template v-else>
      <StudioBar :sides="sides" :current="current" :side="side" :open="open" :device="device" @leave="leave" @go="goSide" @ask="dialog = $event" @step="step" @look="side.looking = !side.looking" @device="device = $event" />
      <div v-if="open && draftsOf(side).elsewhere" class="st-elsewhere" role="alert"><span>{{ t('You went on with this in another window as well. Which one counts?') }}</span>
        <button type="button" class="st-button" @click="countIn('takeOther')">{{ t('The other window') }}</button><button type="button" class="main st-button" @click="countIn('keepMine')">{{ t('This one') }}</button></div>
      <TourStrip v-if="open && tour.isOn && !side.looking" :tour="tour" :covered="isAsked" />
      <div class="st-work" :class="{folded, looking: side && side.looking}">
        <main ref="canvas" class="st-canvas" @click="showPicked"><div v-if="open" class="st-stage" :class="side.devices ? device : 'desktop'"><component :is="side.Canvas" :key="current + side.address" /></div>
          <div v-else class="st-empty">{{ opening ? t('Cooking...') : t('Choose what to work on.') }}</div></main>
        <aside v-if="open && !side.looking" class="st-panel" :class="{fresh}">
          <div class="st-tabs" role="tablist"><button v-for="one in side.tabs" :key="one.key" type="button" role="tab" :aria-selected="one.key === side.tab" @click="side.tab = one.key, folded = false">{{ one.label }}</button>
            <button type="button" class="st-fold" :title="foldTip" :aria-label="foldTip" :aria-expanded="!folded" @click="folded = !folded"><StudioIcon name="fold" /></button></div>
          <div v-if="!folded && tab" class="st-panel-body"><component :is="tab.component" :key="`${current} ${tab.key}`" /></div>
        </aside>
      </div>
      <PublishDialog v-if="dialog === 'publish'" @close="dialog = ''" />
      <HelpDialog v-if="dialog === 'help'" @close="dialog = ''" @tour="showAround" />
      <HistoryDialog v-if="dialog === 'history'" @close="dialog = ''" />
      <MadeHere v-if="dialog === 'made'" @close="dialog = ''" @open="openMade" />
      <DialogBox v-if="dialog === 'pick' && side" :title="t('What do you want to work on?')" :wide="side.widePicker" @close="dialog = ''">
        <p v-if="problem" class="st-warning">{{ problem }}</p>
        <component :is="side.Picker" :key="current" @chosen="chosen" />
      </DialogBox>
      <DialogBox v-if="state.question" :title="state.question.title" @close="state.question.reply(false)">
        <p>{{ state.question.text }}</p>
        <template #foot><button v-if="!state.question.one" type="button" class="btn" @click="state.question.reply(false)">{{ t('Cancel') }}</button><button v-focus type="button" class="btn" :class="state.question.hard ? 'danger' : 'primary'" @click="state.question.reply(!state.question.one)">{{ state.question.one ? t('Close') : state.question.go }}</button></template>
      </DialogBox>
    </template>
  </div>
</template>
