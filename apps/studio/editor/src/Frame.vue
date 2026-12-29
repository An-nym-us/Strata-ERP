<script>
// The frame of Studio: the bar with undo, preview, history and publishing, the thing that is worked on, and the panel beside
// it. What is worked on is a side's (kit.js); the frame knows none of them by name. The address keeps the side and the thing:
// #/screens/12.
import { computed, onBeforeUnmount, onMounted, ref, shallowRef } from 'vue'

import { session } from '@client/server/api.js'
import { untilGiven } from '@client/shared/in-turn.js'
import { answer, attempt, begin, notify, setTheme, state } from '@client/shared/store.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { t } from '@client/shared/texts.js'
import HistoryDialog from './HistoryDialog.vue'
import PublishDialog from './PublishDialog.vue'
import StudioIcon from './kit/StudioIcon.vue'
import { giveSide } from './kit/own-side.js'
import { readSides, startSide } from './sides.js'
import { focus } from '@client/shared/focus.js'
import { forgetPlace, placeBefore } from './way-back.js'

export default {
  name: 'StudioFrame',
  directives: { focus },
  components: { DialogBox, HistoryDialog, PublishDialog, StudioIcon },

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
    const folded = ref(false)
    const problem = ref('')
    const open = computed(() => Boolean(side.value && side.value.address && side.value.draft.ready && !opening.value))
    const tab = computed(() => side.value && side.value.tabs.find((one) => one.key === side.value.tab))

    // Everything done so far is with the server, also what was changed while the rest was on its way; false when it does not
    // take it.
    async function keepAll() {
      const { draft, settled = () => null } = side.value || {}
      if (!draft) {
        return true
      }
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
    }
    // Goes where the address says; without a thing in it the side asks which one.
    async function goToAddress() {
      const [, key, thing] = location.hash.split('/').map(decodeURIComponent)
      const one = sides.value.find((known) => known.key === key) || sides.value[0]
      if (!one) {
        return
      }
      const from = side.value && side.value.address && `#/${current.value}/${encodeURIComponent(side.value.address)}`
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
      document.title = side.value && side.value.title ? `${side.value.title} · Studio` : 'Studio'
    }
    // One after the other, and only to the last place asked for.
    let following = Promise.resolve()
    const follow = () => (following = following.then(goToAddress))
    const go = (key, thing = '') => {
      const next = `#/${key}${thing ? `/${encodeURIComponent(thing)}` : ''}`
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
    const leave = async () => {
      if (await keepAll()) {
        location.href = placeBefore()
      }
    }

    function onKey(event) {
      const control = event.target.closest('select, input:is([type=checkbox], [type=radio], [type=range], [type=color])') // has keys of its own, but nothing to undo
      const typing = !control && event.target.closest('input, textarea, [contenteditable]')
      if (!open.value || dialog.value || state.question || typing) {
        return
      }
      const letter = event.key.toLowerCase()
      const steps = (event.ctrlKey || event.metaKey) && (letter === 'z' || letter === 'y')
      if (control && !steps) {
        return
      }
      if (steps) {
        event.preventDefault()
        side.value.draft[letter === 'y' || event.shiftKey ? 'redo' : 'undo']()
      } else if (!side.value.looking && side.value.key(event)) {
        event.preventDefault()
      }
    }
    const countIn = (which) => attempt(() => side.value.draft[which]())
    // The draft is on its way to the server a moment after each change: leaving within that moment asks first.
    const onLeave = (event) => {
      if (side.value && side.value.draft.waiting) {
        side.value.draft.keep()
        event.preventDefault()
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
    const DEVICES = [['desktop', t('On a computer')], ['tablet', t('On a tablet')], ['phone', t('On a phone')]]
    return { session, state, answer, sides, current, side, ready, open, opening, dialog, device, folded, tab, problem, goSide, chosen, leave, countIn, DEVICES, t }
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
      <header class="st-bar">
        <button type="button" class="quiet st-button" :title="t('Leave Studio. The draft is kept.')" @click="leave"><StudioIcon name="back" /><span>{{ t('Leave') }}</span></button>
        <nav class="st-sides"><button v-for="one in sides" :key="one.key" type="button" :class="{on: one.key === current}" @click="goSide(one)"><StudioIcon :name="one.icon" /><span>{{ one.label }}</span></button></nav>
        <button v-if="side" type="button" class="quiet st-button st-what" :title="t('Choose another one')" @click="dialog = 'pick'"><b>{{ side.title || t('Choose') }}</b><small>{{ side.subtitle }}</small><StudioIcon name="down" :size="13" /></button>
        <span class="st-gap" />
        <template v-if="open">
          <span class="st-kept" :class="{waiting: side.draft.waiting}">{{ side.draft.elsewhere ? t('Not kept yet') : side.draft.waiting ? t('Keeping your draft...') : side.draft.changed ? t('Draft kept. Only you see it.') : '' }}</span>
          <button type="button" class="quiet st-button" :disabled="!side.draft.done.length" :title="t('Undo (Ctrl+Z)')" @click="side.draft.undo()"><StudioIcon name="undo" /></button>
          <button type="button" class="quiet st-button" :disabled="!side.draft.undone.length" :title="t('Redo (Ctrl+Y)')" @click="side.draft.redo()"><StudioIcon name="redo" /></button>
          <template v-if="side.devices"><button v-for="[key, words] in DEVICES" :key="key" type="button" class="quiet st-button" :class="{on: device === key}" :title="words" @click="device = key"><StudioIcon :name="key" /></button></template>
          <button type="button" class="quiet st-button" :class="{on: side.looking}" :aria-pressed="side.looking" @click="side.looking = !side.looking"><StudioIcon name="eye" /><span>{{ side.looking ? t('Back to editing') : t('Preview') }}</span></button>
          <button type="button" class="quiet st-button" @click="dialog = 'history'"><StudioIcon name="clock" /><span>{{ t('History') }}</span></button>
          <button type="button" class="main st-button" :disabled="!side.draft.changed" @click="dialog = 'publish'">{{ t('Review and publish') }}</button>
        </template>
      </header>
      <div v-if="open && side.draft.elsewhere" class="st-elsewhere" role="alert"><span>{{ t('You went on with this in another window as well. Which one counts?') }}</span>
        <button type="button" class="st-button" @click="countIn('takeOther')">{{ t('The other window') }}</button><button type="button" class="main st-button" @click="countIn('keepMine')">{{ t('This one') }}</button></div>
      <div class="st-work" :class="{folded, looking: side && side.looking}">
        <main class="st-canvas"><div v-if="open" class="st-stage" :class="side.devices ? device : 'desktop'"><component :is="side.Canvas" :key="current + side.address" /></div>
          <div v-else class="st-empty">{{ opening ? t('Cooking...') : t('Choose what to work on.') }}</div></main>
        <aside v-if="open && !side.looking" class="st-panel">
          <div class="st-tabs" role="tablist"><button v-for="one in side.tabs" :key="one.key" type="button" role="tab" :aria-selected="one.key === side.tab" @click="side.tab = one.key, folded = false">{{ one.label }}</button>
            <button type="button" class="st-fold" :title="t('Fold the panel away')" @click="folded = !folded"><StudioIcon name="fold" /></button></div>
          <div v-if="!folded && tab" class="st-panel-body"><component :is="tab.component" :key="`${current} ${tab.key}`" /></div>
        </aside>
      </div>
      <PublishDialog v-if="dialog === 'publish'" @close="dialog = ''" />
      <HistoryDialog v-if="dialog === 'history'" @close="dialog = ''" />
      <DialogBox v-if="dialog === 'pick' && side" :title="t('What do you want to work on?')" @close="dialog = ''">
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
