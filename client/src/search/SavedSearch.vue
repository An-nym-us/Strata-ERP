<script>
// The settings of a kept search of one's own: its name, whether the screen starts with it, and whom it is shared with: people
// of one's companies, and everyone in one of them. The server refuses whoever may not see all the search looks at, and says
// who; nothing here decides who may have it.
import { onMounted, reactive } from 'vue'

import { session } from '../server/api.js'
import { attempt } from '../shared/store.js'
import { changeSaved, settingsOf } from './saved.js'
import { t } from '../shared/texts.js'
import { givenForLife } from '../shared/for-life.js'
import DialogBox from '../shared/DialogBox.vue'
import Many2manyTags from '../fields/Many2manyTags.vue'

export default {
  name: 'SavedSearch',
  components: { DialogBox, Many2manyTags },
  props: { saved: Object, action: [Number, String] }, // { id, name }, and the action of the screen it is changed on
  emits: ['close', 'saved'],

  setup(props, { emit, expose }) {
    expose({})
    const { saved } = givenForLife(props, 'saved')
    const said = reactive({ name: saved.name, first: false, people: [], company: 0, ready: false, busy: false })
    const people = { name: 'user_ids', model: 'res.users', type: 'many2many' }
    const companies = (session.user.companies || []).filter((one) => (session.user.allowed_company_ids || []).includes(one.id))
    onMounted(async () => {
      const found = await attempt(() => settingsOf(saved.id))
      Object.assign(said, found || {}, { ready: Boolean(found) })
    })
    const save = async () => {
      said.busy = true
      const done = (await attempt(() => changeSaved(saved.id, { ...said, name: said.name.trim() }, props.action))) !== undefined
      said.busy = false
      if (done) {
        emit('saved')
      }
    }
    return { said, people, companies, save, t }
  },
}
</script>

<template>
  <DialogBox :title="saved.name" :busy="said.busy" @close="$emit('close')">
    <div v-if="said.ready" class="share-search">
      <label class="f-label">{{ t('Name') }}</label>
      <input v-model="said.name" class="f-input share-name" maxlength="200" :aria-label="t('Name')">
      <label class="share-first"><input v-model="said.first" type="checkbox"> {{ t('Start this screen with it') }}</label>
      <label class="f-label">{{ t('People') }}</label>
      <Many2manyTags v-model="said.people" :field="people" :placeholder="t('Nobody')" />
      <label class="f-label">{{ t('Everyone in') }}</label>
      <select v-model.number="said.company" class="f-input share-company" :aria-label="t('Everyone in')">
        <option :value="0">{{ t('No company') }}</option>
        <option v-for="one in companies" :key="one.id" :value="one.id">{{ one.name }}</option>
      </select>
      <p class="muted">{{ t('Only people who may see everything this search looks at receive it.') }}</p>
    </div>
    <template #foot><span class="grow" /><button class="btn quiet" type="button" @click="$emit('close')">{{ t('Cancel') }}</button><button class="btn primary share-save" type="button" :disabled="!said.ready || said.busy || !said.name.trim()" @click="save">{{ t('Save') }}</button></template>
  </DialogBox>
</template>
