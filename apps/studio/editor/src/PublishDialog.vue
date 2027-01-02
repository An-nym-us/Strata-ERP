<script>
// Looking over what is about to be published, and publishing it: what is worth a look first, which keeps nothing back, what
// changed, and who still needs what is taken away. Where the side says where it can be seen now, that stays to be opened.
import { computed, onMounted, ref } from 'vue'

import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { t } from '@client/shared/texts.js'
import { attempt, notify, sure } from '@client/shared/store.js'
import TakenOff from './TakenOff.vue'
import { isAllPutBack, takenOff } from './as-shipped.js'
import NeedLines from './kit/NeedLines.vue'
import StudioIcon from './kit/StudioIcon.vue'
import { useSide } from './kit/own-side.js'

const FIRST = 5 // of what is worth a look, until somebody asks for the rest

export default {
  name: 'PublishDialog',
  directives: { focus },
  components: { DialogBox, NeedLines, StudioIcon, TakenOff },
  emits: ['close'],

  setup(_props, { emit, expose }) {
    expose({})
    const side = useSide()
    const note = ref('')
    const busy = ref(false)
    const settled = ref(false) // every change is in the draft, so that the list names all there is
    const needs = ref([]) // who needs what is taken away; what stops it is refused by the server as well
    const looks = ref([]) // what is worth a look first: toLookAt() in kit.js
    const showsAll = ref(false)
    const shown = computed(() => (showsAll.value ? looks.value : looks.value.slice(0, FIRST)))
    const done = ref(null) // { said, link } once it is published and can be seen
    const stops = computed(() => needs.value.some((line) => line.stops))
    // All that is published goes: one line says it, with what that means for people, and not one for each change.
    const shippedAgain = computed(() => (isAllPutBack(side.draft) ? takenOff(side, side.draft.published.content) : null))
    const sentences = computed(() => (shippedAgain.value ? [side.draft.unsure, t('Everything put back as shipped')].filter(Boolean) : side.sentences()))
    // What changes of each thing that is published, where that is more than one.
    const parts = computed(() => (side.sentenceParts?.() || [{ label: '', sentences: sentences.value }]).map((part, at) => (shippedAgain.value && !at ? { ...part, sentences: sentences.value } : part)))
    const drafts = side.drafts || side.draft // that of the side, or it and another one beside it
    onMounted(async () => {
      await attempt(() => side.settled && side.settled())
      looks.value = (await attempt(() => side.toLookAt && side.toLookAt())) || []
      needs.value = (await attempt(() => side.needs && side.needs())) || []
      settled.value = true
    })
    // Closes this first: what it leads to stands behind it, and has the focus then.
    const lookAt = (one) => {
      emit('close')
      one.go()
    }
    // `work` gives what to say when it is done (`published` in kit.js), or false when it was refused: that is said already, or asked by the frame,
    // under this dialog.
    const run = async (work) => {
      if (busy.value || !settled.value) {
        return
      }
      busy.value = true
      const said = await work().finally(() => (busy.value = false))
      if (said && said.said) { // not "link": every text has a member of that name in JavaScript
        done.value = said
        return
      }
      if (said) {
        notify(said, 'ok')
      }
      if (said || drafts.elsewhere) {
        emit('close')
      }
    }
    const publish = (over) =>
      !stops.value &&
      run(async () => {
        const number = await drafts.publish(note.value.trim(), over)
        return number !== false && (side.published ? side.published() : t('Published. Everybody sees it now.'))
      })
    const drop = async () => {
      if (await sure(t('Throw the draft away? What you changed since the last time it was published is gone.'), t('Throw it away'), true)) {
        await run(async () => (await drafts.drop()) !== false && t('The draft is gone. Nothing changed for anybody.'))
      }
    }
    return { side, drafts, note, busy, settled, looks, showsAll, shown, needs, stops, done, shippedAgain, sentences, parts, lookAt, publish, drop, t }
  },
}
</script>

<template>
  <DialogBox v-if="done" :title="t('Published')" @close="$emit('close')">
    <p>{{ done.said }}</p>
    <template #foot>
      <a v-focus class="btn primary st-link-as-button" v-bind="done.link">{{ t('See it') }}</a>
      <button type="button" class="btn" @click="$emit('close')">{{ t('Go on') }}</button>
    </template>
  </DialogBox>
  <DialogBox v-else :title="t('Review and publish')" :busy="busy" @close="$emit('close')">
    <p v-if="drafts.overtaken" class="st-warning">{{ t('{0} published a newer version while you were working. Publishing yours puts it in the place of theirs, which stays in the history.', drafts.history[0] ? drafts.history[0].author : t('Somebody')) }}</p>
    <template v-if="looks.length">
      <p class="st-hint">{{ t('Worth a look first:') }}</p>
      <ul class="st-changes"><li v-for="(one, at) in shown" :key="at"><button v-if="one.go" type="button" class="st-choice" @click="lookAt(one)"><StudioIcon :name="one.icon" /><span>{{ one.said }}</span></button><template v-else><StudioIcon :name="one.icon" /><span>{{ one.said }}</span></template></li>
        <li v-if="shown.length < looks.length"><button type="button" class="st-button" @click="showsAll = true">{{ t('and {0} more', looks.length - shown.length) }}</button></li></ul>
      <p class="st-hint">{{ t('What changes:') }}</p>
    </template>
    <template v-for="part in parts" :key="part.label">
      <h4 v-if="part.label">{{ part.label }}</h4>
      <ul class="st-changes"><li v-for="sentence in part.sentences" :key="sentence"><StudioIcon name="tick" />{{ sentence }}</li></ul>
    </template>
    <TakenOff v-if="shippedAgain" :told="shippedAgain" />
    <template v-if="needs.length">
      <p class="st-hint">{{ stops ? t('This cannot be published yet. Show again what has to stay:') : t('It is still needed:') }}</p>
      <NeedLines :lines="needs" />
    </template>
    <label class="st-row"><span class="st-label">{{ t('A note for the history') }}</span><input v-model="note" type="text" maxlength="200" :placeholder="t('What you changed and why')"></label>
    <p class="st-hint">{{ side.whenSeen && side.whenSeen() || t('Everybody sees it as soon as it is published.') }} {{ t('The version before it can be brought back from the history.') }}</p>
    <template #foot>
      <button type="button" class="btn" :disabled="busy || !settled" @click="drop">{{ t('Throw the draft away') }}</button>
      <button type="button" class="btn primary" :disabled="busy || !settled || stops" @click="publish(drafts.overtaken)">{{ drafts.overtaken ? t('Publish mine over it') : t('Publish') }}</button>
    </template>
  </DialogBox>
</template>
