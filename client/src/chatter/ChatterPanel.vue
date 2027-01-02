<script>
// The chatter of the record in a form (<chatter/> in its view): write a comment, plan an activity, follow the record, and
// below it what was said and changed, day by day, the newest first. The notes have a place of their own under it (NotesPanel.vue).
// The form is drawn anew after each save, so what was read and typed is kept outside it: the
// messages with the form (`form.chat`), a text not sent yet with the session (`state.drafts`).
import { computed, inject, onMounted, reactive, ref, shallowRef, watch } from 'vue'
import { RouterLink } from 'vue-router'

import { api, session } from '../server/api.js'
import { activityKinds, changesOf, daysOf, gathered, newLetter } from './chatter.js'
import { idsOf } from '../shared/format.js'
import { look } from './inbox.js'
import { actionAddress } from '../settings/settings.js'
import { prepareLetter } from './letters.js'
import { useMessages } from './messages.js'
import { formatMoment } from '../server/moments.js'
import { attempt, nameOf, notify, offerUndo, state, sure } from '../shared/store.js'
import { t } from '../shared/texts.js'
import ActivityCard from './ActivityCard.vue'
import ActivityIcon from './ActivityIcon.vue'
import ActivityPlan from './ActivityPlan.vue'
import ChatterMessage from './ChatterMessage.vue'
import ChatterReceivers from './ChatterReceivers.vue'
import ChatterWriter from './ChatterWriter.vue'
import FaceMark from '../shared/FaceMark.vue'
import FilesField from '../files/FilesField.vue'
import NotesPanel from './NotesPanel.vue'

export default {
  name: 'ChatterPanel',
  components: { ActivityCard, ActivityIcon, ActivityPlan, ChatterMessage, ChatterReceivers, ChatterWriter, FaceMark, FilesField, NotesPanel, RouterLink },

  setup(_props, { expose }) {
    expose({})
    const form = inject('form')
    const { model, fields } = form
    const talks = Boolean(fields.message_ids)
    const plans = Boolean(fields.activity_ids)
    form.chat ||= reactive({ ready: false, messages: [], more: false, activities: [], followers: [], files: [], made: null, notes: false })
    const { chat } = form
    const key = `${model},${form.id || 0}`
    state.drafts[key] ||= newLetter()
    const letter = computed(() => state.drafts[key] || newLetter()) // what is being written; gone once somebody else logs in
    const changeLetter = (one, changes) => Object.assign(one, changes)
    const offers = ref({ from: '', subject: '', people: [], contacts: false }) // whom it could go to by email
    const attaching = ref(state.drafts[key].files.length > 0)
    const writing = ref('comment') // the open tab: 'comment' | 'plan'
    const icons = ref({})
    const mine = computed(() => chat.followers.includes(session.user.uid))

    // What is shown around the messages: what is planned, who follows, the record's files, who made it.
    const around = async (ask, quiet) => {
      const [activities, about] = await Promise.all([
        plans && ask(`${model}.activity`, 'search', { domain: [['res_id', '=', form.id]], fields: ['activity_type_id', 'summary', 'note', 'date_deadline', 'user_id'] }, quiet),
        ask(model, 'read', { ids: [form.id], fields: ['create_uid', 'create_date', ...(talks ? ['message_follower_ids', 'attachment_ids'] : [])] }, quiet),
      ])
      return () => {
        chat.activities = activities ? activities.records : []
        chat.made = about.records[0] || null
        chat.followers = (chat.made && chat.made.message_follower_ids) || []
        chat.files = (chat.made && chat.made.attachment_ids) || []
      }
    }
    const { editing, busy, load, loadIn, reload, run, send, deeds } = useMessages(form, chat, talks ? [['kind', '!=', 'note']] : null, around)
    // Whom the record's messages can go to by email. Those who took part before are chosen, until the writer has said.
    const askReceivers = async () => {
      offers.value = JSON.parse(await api.call(model, [form.id], 'message_recipients', []))
      chat.notes = offers.value.notes === true
      if (!letter.value.asked) {
        Object.assign(letter.value, { asked: true, to: offers.value.from ? offers.value.people.filter((one) => one.ticked) : [] })
      }
    }
    // A letter a button of the form asks for: got ready here, in sight, for the writer to read and send. Where no email can go
    // out, why is said instead.
    const place = shallowRef(null)
    const offered = ref(false)
    const prepare = async () => {
      const asked = form.letterWanted
      if (!asked || !offered.value) {
        return
      }
      form.letterWanted = null
      writing.value = 'comment'
      place.value.scrollIntoView({ block: 'start', behavior: 'smooth' })
      if (!offers.value.from) {
        notify(offers.value.why)
        return
      }
      await prepareLetter({ record: form, letter: letter.value, change: changeLetter, offers: offers.value }, asked)
    }
    watch([() => form.letterWanted, offered], prepare, { flush: 'post' })
    // Where whoever may set email up does it: the Settings screen, opened at its page about email.
    const mending = computed(() => ({ ...actionAddress(offers.value.settings), query: { app: 'mail' } }))
    onMounted(async () => {
      if (plans) {
        attempt(async () => (icons.value = Object.fromEntries((await activityKinds()).map((kind) => [kind.id, kind.icon]))))
      }
      if (form.id) {
        await reload()
        if (talks) {
          await attempt(askReceivers)
          offered.value = true
        }
      }
    })

    // Sends what is written. While no email has gone out yet it can be taken back, and is then there to be changed.
    const post = async () => {
      const done = await send(key, 'comment')
      if (!done) {
        return
      }
      const { sent, said: { id, emails, undo } } = done
      attaching.value = letter.value.files.length > 0
      if (emails) {
        const back = async () => {
          if (await run('message_undo', [id])) {
            state.drafts[key] = sent
            attaching.value = sent.files.length > 0
          }
        }
        offerUndo(t('On its way to {0}', sent.to.map((one) => one.name).join(', ')), back, null, undo - 1)
        loadIn((undo + 3) * 1000)
      }
      attempt(askReceivers)
    }
    const follow = () => run(mine.value ? 'message_unsubscribe' : 'message_subscribe')
    const changed = async () => {
      await reload()
      look()
    }
    const planned = async () => {
      writing.value = 'comment'
      await changed()
    }
    // The record's files are kept as they are added and taken off, one by one: others add to them too.
    const changeFiles = async (files) => {
      const [now, before] = [idsOf(files), idsOf(chat.files)]
      const gone = chat.files.filter((one) => !now.includes(one.id))
      if (gone.length && !(await sure(t('Delete {0}? This cannot be undone.', gone.map((one) => one.name).join(', ')), t('Delete'), true))) {
        return
      }
      const commands = [...now.filter((id) => !before.includes(id)).map((id) => [4, id]), ...gone.map((one) => [3, one.id])]
      await attempt(() => api.model(model, 'write', { ids: [form.id], values: { attachment_ids: commands } }))
      await reload()
    }
    // A change of nothing this person may see is none to them.
    const days = computed(() => daysOf(gathered(chat.messages).filter((one) => one.kind !== 'change' || changesOf(one.tracking, fields).length)))
    const names = computed(() => chat.followers.map((id) => ({ id, name: nameOf('res.users', id) })))
    return { place, mending, form, chat, talks, plans, letter, changeLetter, offers, attaching, writing, icons, mine, days, names, editing, busy, deeds, load, post, follow, planned, changed, changeFiles, formatMoment, attempt, t }
  },
}
</script>

<template>
  <section ref="place" class="chatter" :aria-label="t('Chatter')">
    <p v-if="!form.id" class="chatter-new muted">{{ t('Comments and activities start once the record is saved.') }}</p>
    <template v-else>
      <div class="chatter-tabs">
        <button v-if="talks" class="tab" :class="{on: writing === 'comment'}" type="button" @click="writing = 'comment'">{{ t('Comment') }}</button>
        <button v-if="plans && !form.locked" class="tab" :class="{on: writing === 'plan'}" type="button" @click="writing = 'plan'">{{ t('Activity') }}</button>
        <div v-if="talks" class="chatter-follow">
          <div v-if="names.length" class="faces followers" :title="t('Followers')"><FaceMark v-for="one in names.slice(0, 4)" :id="one.id" :key="one.id" :name="one.name" model="res.users" /><span v-if="names.length > 4" class="face more" :title="names.slice(4).map((one) => one.name).join(', ')">+{{ names.length - 4 }}</span></div>
          <button class="btn follow quiet" :class="{on: mine}" type="button" :disabled="busy || !chat.ready" :aria-pressed="mine" :aria-label="t('Follow')" :title="mine ? t('You follow this record: press to stop') : t('Follow: comments on this record come to your inbox')" @click="follow"><ActivityIcon icon="eye" /></button>
        </div>
      </div>
      <div :key="writing === 'plan' ? 'plan' : 'write'" class="chatter-top" :class="writing">
        <ActivityPlan v-if="writing === 'plan'" :id="form.id" :model="form.model" @done="planned" @cancel="writing = 'comment'" />
        <ChatterWriter
          v-else-if="talks" :id="form.id" v-model="letter.text" :model="form.model" :people="letter.people" :busy="busy || letter.making > 0" attaches :filled="letter.files.length > 0"
          :hint="t('Write to the followers...')" :label="t('Send')" @send="post" @mention="(one) => letter.people.push(one)" @attach="attaching = !attaching"
        >
          <FilesField v-if="attaching || letter.files.length" v-model="letter.files" several />
          <ChatterReceivers v-if="offers.from" :record="form" :letter="letter" :change="changeLetter" :offers="offers" :about="offers.subject" />
          <p v-else-if="offers.why" class="muted receivers-none">{{ offers.why }} <RouterLink v-if="offers.settings" :to="mending">{{ t('Set it up') }}</RouterLink></p>
        </ChatterWriter>
      </div>
      <div v-if="talks && chat.ready && (!form.locked || chat.files.length)" class="chatter-files">
        <h3 class="chatter-title">{{ t('Files') }}<span v-if="chat.files.length" class="chatter-count">{{ chat.files.length }}</span></h3>
        <FilesField several :model-value="chat.files" :readonly="form.locked" @update:model-value="changeFiles" />
      </div>
      <div v-if="chat.activities.length" class="chatter-acts">
        <h3 class="chatter-title">{{ t('Planned activities') }}</h3>
        <transition-group name="act"><ActivityCard v-for="one in chat.activities" :id="form.id" :key="one.id" :model="form.model" :activity="one" :icon="icons[one.activity_type_id.id]" :may="!form.locked" @changed="changed" /></transition-group>
      </div>
      <div v-if="!chat.ready" class="chatter-wait" aria-hidden="true"><i /><i /><i /></div>
      <div v-else class="chatter-days">
        <section v-for="day in days" :key="day.day">
          <h3 class="chatter-day"><span>{{ day.title }}</span></h3>
          <transition-group name="msg">
            <ChatterMessage v-for="message in day.messages" :key="message.id" :message="message" :editing="editing" :busy="busy" :hint="t('Write to the followers...')" v-on="deeds" />
          </transition-group>
        </section>
        <button v-if="chat.more" class="btn chatter-more quiet" type="button" @click="attempt(() => load({older: true}))">{{ t('Show older') }}</button>
        <p v-else-if="chat.made && chat.made.create_date" class="chatter-made muted">{{ t('Created by {0} on {1}', chat.made.create_uid ? chat.made.create_uid.name : t('The system'), formatMoment(chat.made.create_date)) }}</p>
      </div>
      <NotesPanel v-if="chat.notes" />
    </template>
  </section>
</template>
