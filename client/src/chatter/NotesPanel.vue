<script>
// The notes on a record, below its messages and unlike them: what colleagues are to know who open it. How many there are,
// a box to write one, and the newest first. A note goes to nobody by email and is shown to nobody outside: the server sees
// to that (apps/mail/Mail.h), and this panel is drawn only for whoever it says is a colleague.
import { computed, inject, onMounted, reactive, ref } from 'vue'

import { formatNumber } from '../server/moments.js'
import { attempt, state } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { newLetter } from './chatter.js'
import { useMessages } from './messages.js'
import ChatterMessage from './ChatterMessage.vue'
import ChatterWriter from './ChatterWriter.vue'
import FilesField from '../files/FilesField.vue'

const MANY = 1000 // counted that far
const ONLY = [['kind', '=', 'note']]

export default {
  name: 'NotesPanel',
  components: { ChatterMessage, ChatterWriter, FilesField },

  setup(_props, { expose }) {
    expose({})
    const form = inject('form')
    form.notes ||= reactive({ ready: false, messages: [], more: false, count: 0 })
    const { notes } = form
    const key = `${form.model},${form.id}/notes`
    state.drafts[key] ||= newLetter()
    const letter = computed(() => state.drafts[key] || newLetter())
    const attaching = ref(state.drafts[key].files.length > 0)
    const count = async (ask, quiet) => {
      const counted = await ask(`${form.model}.message`, 'count', { domain: [['res_id', '=', form.id], ...ONLY], limit: MANY + 1 }, quiet)
      return () => (notes.count = counted.count)
    }
    const { load, reload, send, editing, busy, deeds } = useMessages(form, notes, ONLY, count)
    onMounted(reload)
    const post = async () => {
      if (await send(key, 'note')) {
        attaching.value = letter.value.files.length > 0
      }
    }
    const counted = computed(() => (notes.count > MANY ? `${formatNumber(MANY)}+` : formatNumber(notes.count)))
    return { form, notes, letter, attaching, post, counted, load, editing, busy, deeds, attempt, t }
  },
}
</script>

<template>
  <section class="notes" :aria-label="t('Notes')">
    <h3 class="notes-title"><svg viewBox="0 0 16 16" aria-hidden="true"><path d="M2.500 2.500h11v7l-4 4h-7zM13.500 9.500h-4v4M5 5.500h6M5 8.200h3.500" /></svg>{{ t('Notes') }}<span class="chatter-count">{{ counted }}</span><span class="muted">{{ t('for colleagues only, never sent') }}</span></h3>
    <ChatterWriter
      :id="form.id" v-model="letter.text" :model="form.model" :people="letter.people" :busy="busy" attaches :filled="letter.files.length > 0"
      :hint="t('Write a note for whoever opens this record...')" :label="t('Write note')" @send="post" @mention="(one) => letter.people.push(one)" @attach="attaching = !attaching"
    >
      <FilesField v-if="attaching || letter.files.length" v-model="letter.files" several />
    </ChatterWriter>
    <transition-group name="msg">
      <ChatterMessage v-for="one in notes.messages" :key="one.id" :message="one" :editing="editing" :busy="busy" :hint="t('Write a note for whoever opens this record...')" dated v-on="deeds" />
    </transition-group>
    <button v-if="notes.more" class="btn chatter-more quiet" type="button" @click="attempt(() => load({older: true}))">{{ t('Show older notes') }}</button>
  </section>
</template>
