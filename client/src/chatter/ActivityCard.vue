<script>
// One planned activity of a record: what, whose, by when; ticked off with a word about it,
// changed, or taken away, by whoever may change the record.
import { computed, ref } from 'vue'

import { api } from '../server/api.js'
import { dueOf } from './chatter.js'
import { attempt, sure } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { focus } from '../shared/focus.js'
import ActivityIcon from './ActivityIcon.vue'
import ActivityPlan from './ActivityPlan.vue'
import FaceMark from '../shared/FaceMark.vue'

export default {
  name: 'ActivityCard',
  components: { ActivityIcon, ActivityPlan, FaceMark },
  directives: { focus },
  props: { model: String, id: Number, activity: Object, icon: String, may: Boolean },
  emits: ['changed'],

  setup(props, { emit, expose }) {
    expose({})
    const open = ref('') // '' | 'done' | 'edit'
    const said = ref('')
    const busy = ref(false)
    const due = computed(() => dueOf(props.activity.date_deadline))
    const run = async (work) => {
      busy.value = true
      const done = await attempt(async () => {
        await work()
        return true
      })
      busy.value = false
      if (done) {
        emit('changed')
      }
    }
    const finish = () => run(() => api.call(`${props.model}.activity`, [props.activity.id], 'action_feedback', [said.value]))
    const drop = async () => (await sure(t('Take this activity away?'), t('Take away'), true)) && run(() => api.model(`${props.model}.activity`, 'unlink', { ids: [props.activity.id] }))
    const saved = () => {
      open.value = ''
      emit('changed')
    }
    return { open, said, busy, due, finish, drop, saved, t }
  },
}
</script>

<template>
  <div class="act" :class="due.tone">
    <span class="act-badge"><ActivityIcon :icon="icon" /></span>
    <div class="act-body">
      <ActivityPlan v-if="open === 'edit'" :id="id" :model="model" :activity="activity" @done="saved" @cancel="open = ''" />
      <template v-else>
        <div class="act-head"><span class="act-due" :title="activity.date_deadline">{{ due.text }}</span><b>{{ activity.summary || activity.activity_type_id.name }}</b><span class="act-whose"><FaceMark :id="activity.user_id.id" :name="activity.user_id.name" model="res.users" />{{ activity.user_id.name }}</span></div>
        <p v-if="activity.note" class="act-note">{{ activity.note }}</p>
        <div v-if="may" class="act-tools">
          <button class="act-tool done" type="button" @click="open = open === 'done' ? '' : 'done'">✓ {{ t('Mark as done') }}</button>
          <button class="act-tool" type="button" @click="open = 'edit'">{{ t('Edit') }}</button>
          <button class="act-tool" type="button" :disabled="busy" @click="drop">{{ t('Cancel') }}</button>
        </div>
        <form v-if="open === 'done'" class="act-done" @submit.prevent="finish">
          <input v-model="said" v-focus class="f-input" type="text" :placeholder="t('How did it go? (optional)')" :aria-label="t('How did it go? (optional)')" @keydown.esc="open = ''">
          <button class="btn primary" type="submit" :disabled="busy">{{ t('Done') }}</button>
        </form>
      </template>
    </div>
  </div>
</template>
