<script>
// Who changed a screen's XML and when, the latest first: each text can be compared with what everybody has now, and put back
// into the editor, where it is tried like any other before it is saved.
import { ref } from 'vue'

import { formatMoment } from '../server/moments.js'
import FaceMark from '../shared/FaceMark.vue'
import { t } from '../shared/texts.js'
import ViewDifference from './ViewDifference.vue'

export default {
  name: 'ViewHistory',
  components: { FaceMark, ViewDifference },
  props: { history: { type: Array, required: true }, kept: { type: String, default: '' } }, // [{ id, create_uid, create_date, arch }]
  emits: ['restore'],

  setup(_props, { expose }) {
    expose({})
    const open = ref(0) // the id of the one being compared
    return { t, open, formatMoment }
  },
}
</script>

<template>
  <p v-if="!history.length" class="editor-note muted">{{ t('Nobody has changed this screen yet.') }}</p>
  <ol v-else class="view-history">
    <li v-for="(one, at) in history" :key="one.id">
      <div class="view-history-line">
        <FaceMark v-if="one.create_uid" :id="one.create_uid.id" :name="one.create_uid.name" model="res.users" />
        <span class="view-history-who"><strong>{{ one.create_uid ? one.create_uid.name : t('Somebody') }}</strong><small>{{ formatMoment(one.create_date, 'minute') }}<template v-if="!one.arch"> · {{ t('took everything back') }}</template></small></span>
        <span v-if="at === 0" class="view-history-now">{{ t('Now') }}</span>
        <template v-else>
          <button class="btn quiet" type="button" :aria-expanded="open === one.id" @click="open = open === one.id ? 0 : one.id">{{ t('Compare') }}</button>
          <button class="btn quiet" type="button" @click="$emit('restore', one.arch || '')">{{ t('Put back') }}</button>
        </template>
      </div>
      <ViewDifference v-if="open === one.id" :before="one.arch || ''" :now="kept" :same="t('The same as now.')" />
    </li>
  </ol>
</template>
