<script>
// The window "Help": what the keys do and what is good to know, those of the frame and those of the side that is open (its `help`,
// kit.js). It says `tour` when somebody wants to be shown around, where the side has steps for it.
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { useSide } from './kit/own-side.js'
import './help.css'

// The frame's own keys (Frame.vue), before those of the side.
const KEYS = [
  [t('Ctrl+Z'), t('Undo the last change')],
  [t('Ctrl+Y'), t('Bring back what was undone')],
  ['?', t('Open this window')],
  [t('Escape'), t('Close a window, or leave the preview')],
]
const isMac = () => /Mac|iPhone|iPad/u.test(globalThis.navigator?.platform || '')

export default {
  name: 'HelpDialog',
  components: { DialogBox },
  emits: ['close', 'tour'],

  setup(_props, { expose }) {
    expose({})
    const { keys = [], notes = [], tour } = useSide().help || {}
    const all = [...KEYS, ...keys].map(([pressed, does]) => ({ pressed: isMac() ? pressed.replaceAll('Ctrl', 'Cmd') : pressed, does }))
    return { all, notes, hasTour: Boolean(tour?.steps.length), t }
  },
}
</script>

<template>
  <DialogBox :title="t('Help')" @close="$emit('close')">
    <div v-if="hasTour" class="st-help-tour"><p>{{ t('New here? This shows you the most important things in a minute or two.') }}</p>
      <button type="button" class="btn primary" @click="$emit('tour')">{{ t('Show me around') }}</button></div>
    <template v-if="notes.length"><h3 class="st-help-head">{{ t('Good to know') }}</h3>
      <ul class="st-help-notes"><li v-for="note in notes" :key="note">{{ note }}</li></ul></template>
    <h3 class="st-help-head">{{ t('Keys') }}</h3>
    <dl class="st-help-keys"><div v-for="one in all" :key="one.pressed + one.does"><dt><kbd dir="auto">{{ one.pressed }}</kbd></dt><dd>{{ one.does }}</dd></div></dl>
  </DialogBox>
</template>
