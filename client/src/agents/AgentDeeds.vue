<script>
// What an AI agent did, the latest first; what it was refused is marked.
import { onMounted, reactive } from 'vue'

import { deedWords, lastChange } from './agents.js'
import { api } from '../server/api.js'
import { formatValue } from '../shared/format.js'
import { staggerOf } from '../shared/motion.js'
import { attempt } from '../shared/store.js'
import { t } from '../shared/texts.js'

export default {
  name: 'AgentDeeds',
  props: { agent: { type: Number, required: true } },

  setup(props, { expose }) {
    expose({})
    const data = reactive({ deeds: null, older: 0 })
    const more = () =>
      attempt(async () => {
        const got = await api.agentDeeds(props.agent, data.older)
        data.deeds = [...(data.deeds || []), ...got]
        data.older = lastChange(got)
      })
    onMounted(more)
    const moment = (text) => formatValue(text, { type: 'datetime' }, 'minute')
    return { data, more, deedWords, moment, staggerOf, t }
  },
}
</script>

<template>
  <p v-if="data.deeds && !data.deeds.length" class="muted">{{ t('It did nothing yet.') }}</p>
  <ol v-else-if="data.deeds" class="agent-deeds">
    <li v-for="(deed, at) in data.deeds" :key="deed.id" :class="{refused: deed.refused, looked: !deed.ids}" :style="{'--i': staggerOf(at)}">
      <span class="agent-when muted">{{ moment(deed.when) }}</span>
      <span>
        {{ deedWords(deed) }}<template v-if="deed.ids"> ({{ deed.ids }})</template><template v-if="deed.tool !== 'call_method' && deed.fields">: {{ deed.fields }}</template>
        <b v-if="deed.refused">{{ t('refused') }}</b>
        <span v-if="deed.times > 1" class="muted">{{ t('{0} times', deed.times) }}</span>
      </span>
    </li>
    <li v-if="data.older"><button class="btn link" type="button" @click="more">{{ t('Older changes') }}</button></li>
  </ol>
</template>
