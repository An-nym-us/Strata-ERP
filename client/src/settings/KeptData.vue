<script>
// What earlier versions of an app left in the database, for who administers it: values of fields and records of models the
// version of now does not have. It costs nothing to leave it; deleting asks for its name, as uninstalling an app does.
import { computed, ref } from 'vue'

import { api } from '../server/api.js'
import { leftName, namesApp, titleOf } from './apps.js'
import { attempt, notify } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { focus } from '../shared/focus.js'
import DialogBox from '../shared/DialogBox.vue'

export default {
  name: 'KeptData',
  directives: { focus },
  components: { DialogBox },
  props: { app: { type: String, required: true }, kept: { type: Array, required: true } },
  emits: ['close', 'changed'],

  setup(props, { emit, expose }) {
    expose({})
    const going = ref(null) // what is asked about, before it is deleted
    const typed = ref('')
    const working = ref(false)
    const isNamed = computed(() => Boolean(going.value) && !working.value && namesApp(typed.value, leftName(going.value)))
    const ask = (one) => {
      typed.value = ''
      going.value = one
    }
    const remove = async () => {
      const { model, field } = going.value
      working.value = true
      const got = await attempt(() => api.changeApps(`${props.app}/delete_kept`, { model, field, confirm: leftName(going.value) }))
      working.value = false
      if (got) {
        notify(t('{0} is deleted', going.value.description), 'ok')
        emit('changed', got.apps)
      }
    }
    return { going, typed, working, isNamed, ask, remove, leftName, titleOf, t }
  },
}
</script>

<template>
  <DialogBox v-if="going" question :title="t('Delete {0}?', going.description)" @close="going = null">
    <p class="goes-for-good"><b>{{ t('What {0} records hold there is deleted for good. Only a backup brings it back.', going.count.toLocaleString()) }}</b></p>
    <label class="goes-name"><span>{{ t('Type {0} to go on', leftName(going)) }}</span><input id="kept-name" v-model="typed" v-focus class="f-input" type="text" autocomplete="off" @keydown.enter="isNamed && remove()"></label>
    <template #foot><span class="grow" /><button class="btn quiet" type="button" @click="going = null">{{ t('Cancel') }}</button><button class="btn danger" type="button" :disabled="!isNamed" @click="remove">{{ t('Delete for good') }}</button></template>
  </DialogBox>
  <DialogBox v-else :title="t('Kept from earlier versions of {0}', titleOf(app))" @close="$emit('close')">
    <p>{{ kept.length ? t('This version does not use these any more. They stay until you delete them, and a version that has them again finds them.') : t('Nothing is left that holds anything.') }}</p>
    <ul v-if="kept.length" class="kept-list">
      <li v-for="one in kept" :key="`${one.model} ${one.field}`">
        <span class="kept-what"><b>{{ one.description }}</b><span class="muted">{{ one.field ? `${one.model}.${one.field}` : one.model }}</span></span>
        <span class="kept-count">{{ one.count.toLocaleString() }}</span>
        <button class="btn quiet" type="button" @click="ask(one)">{{ t('Delete') }}</button>
      </li>
    </ul>
    <template #foot><span class="grow" /><button class="btn quiet" type="button" @click="$emit('close')">{{ t('Close') }}</button></template>
  </DialogBox>
</template>
