<script>
// One message of a record: who wrote it and when, what it says or what was changed, its files, and how far its emails are.
// Its writer changes it in place (`editing`, the text as it is being changed: messages.js) or deletes it. `dated`: with its
// day, where the messages do not stand under their days.
import { computed, inject } from 'vue'

import { session } from '../server/api.js'
import { formatMoment } from '../server/moments.js'
import { t } from '../shared/texts.js'
import { cameByEmail, changesOf, clockOf, cutNames, emailsOf, whoWrote } from './chatter.js'
import ActivityIcon from './ActivityIcon.vue'
import ChatterWriter from './ChatterWriter.vue'
import FaceMark from '../shared/FaceMark.vue'
import FilesField from '../files/FilesField.vue'

export default {
  name: 'ChatterMessage',
  components: { ActivityIcon, ChatterWriter, FaceMark, FilesField },
  props: { message: Object, editing: Object, busy: Boolean, dated: Boolean, hint: String },
  emits: ['edit', 'retype', 'mention', 'keep', 'remove', 'retry'],

  setup(props, { expose }) {
    expose({})
    const form = inject('form')
    const own = computed(() => ['comment', 'note'].includes(props.message.kind) && Boolean(props.message.author_id) && props.message.author_id.id === session.user.uid)
    const changing = computed(() => Boolean(props.editing) && props.editing.id === props.message.id)
    const whose = computed(() => whoWrote(props.message, t('The system')))
    const when = computed(() => (props.dated ? formatMoment(props.message.create_date, 'minute') : clockOf(props.message.create_date)))
    return { form, own, changing, whose, when, cameByEmail, changesOf, cutNames, emailsOf, formatMoment, t }
  },
}
</script>

<template>
  <article class="msg" :class="message.kind">
    <FaceMark :id="message.author_id ? message.author_id.id : 0" :name="whose" model="res.users" />
    <div class="msg-body">
      <div class="msg-head"><b>{{ whose }}</b><span v-if="cameByEmail(message)" class="email msg-kind" :title="t('This came by email. Who wrote it is known by the address alone.')">{{ t('By email') }}</span><time :title="formatMoment(message.create_date)">{{ when }}</time><span v-if="message.edited_on" class="muted" :title="formatMoment(message.edited_on)">{{ t('edited') }}</span>
        <span v-if="own && !changing" class="msg-tools"><button type="button" @click="$emit('edit', message)">{{ t('Edit') }}</button><button type="button" @click="$emit('remove', message)">{{ t('Delete') }}</button></span>
      </div>
      <ChatterWriter
        v-if="changing" :id="form.id" :model-value="editing.text" :model="form.model" :people="editing.people" :busy="busy" :hint="hint" :label="t('Save')" focused cancels
        @send="$emit('keep', $event)" @update:model-value="$emit('retype', $event)" @mention="$emit('mention', $event)" @cancel="$emit('edit', null)"
      />
      <div v-else-if="message.kind === 'change'" class="msg-changes">
        <div v-for="one in changesOf(message.tracking, form.fields)" :key="one.name" class="msg-change"><span class="msg-field">{{ one.label }}</span><span class="msg-old">{{ one.old || t('None') }}</span><span class="msg-arrow" aria-hidden="true">→</span><span class="msg-now">{{ one.now || t('None') }}</span></div>
      </div>
      <div v-else-if="message.kind === 'done' && message.activity" class="msg-done"><ActivityIcon :icon="message.activity.icon" /><span><b>{{ message.activity.type }}</b> {{ t('done') }}<template v-if="message.activity.summary">: {{ message.activity.summary }}</template></span><p v-if="message.activity.feedback">{{ message.activity.feedback }}</p></div>
      <p v-else class="msg-text"><template v-for="(part, at) in cutNames(message.body || '', message.mentions)" :key="at"><span v-if="part.name" class="msg-name">{{ part.name }}</span><template v-else>{{ part.text }}</template></template></p>
      <details v-if="message.earlier" class="msg-earlier"><summary>{{ t('Earlier letters') }}</summary><p class="msg-text">{{ message.earlier }}</p></details>
      <FilesField v-if="(message.attachment_ids || []).length" class="msg-files" several readonly :model-value="message.attachment_ids" />
      <ul v-if="emailsOf(message).length" class="msg-emails">
        <li v-for="(one, at) in emailsOf(message)" :key="at" :class="one.tone"><span class="msg-email-mark" aria-hidden="true" /><b>{{ one.name }}</b> {{ one.words }}</li>
        <li v-if="own && emailsOf(message).some((one) => one.tone === 'failed')"><button class="btn link" type="button" :disabled="busy" @click="$emit('retry', message)">{{ t('Try again') }}</button></li>
      </ul>
    </div>
  </article>
</template>
