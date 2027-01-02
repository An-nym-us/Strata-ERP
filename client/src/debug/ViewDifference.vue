<script>
// Two texts, one line under the other as far as they are the same, and what is gone from the one and new in the other marked.
// Long parts without a change are folded away until somebody opens them.
import { computed, ref, watch } from 'vue'

import { t } from '../shared/texts.js'
import { foldedDifference, lineDifference } from './line-difference.js'

const SIGNS = { gone: '−', new: '+', same: '' }

export default {
  name: 'ViewDifference',
  props: { before: { type: String, default: '' }, now: { type: String, default: '' }, same: { type: String, required: true } },

  // same: what is said when nothing differs
  setup(props, { expose }) {
    expose({})
    const open = ref(new Set())
    const all = computed(() => lineDifference(props.before, props.now))
    const differs = computed(() => all.value.some((row) => row.kind !== 'same'))
    const rows = computed(() => foldedDifference(all.value).flatMap((row, at) => (row.kind === 'fold' && open.value.has(at) ? row.lines : [{ ...row, at }])))
    const unfold = (at) => (open.value = new Set([...open.value, at]))
    watch(all, () => (open.value = new Set()))
    return { t, differs, rows, unfold, SIGNS }
  },
}
</script>

<template>
  <p v-if="!differs" class="editor-note muted">{{ same }}</p>
  <div v-else class="difference">
    <template v-for="(row, at) in rows" :key="at">
      <button v-if="row.kind === 'fold'" class="difference-fold" type="button" @click="unfold(row.at)">{{ t('{0} lines the same', row.lines.length) }}</button>
      <div v-else class="difference-line" :class="row.kind"><span class="difference-sign" aria-hidden="true">{{ SIGNS[row.kind] }}</span><span v-if="row.kind !== 'same'" class="sr">{{ row.kind === 'gone' ? t('Gone') : t('New') }}</span>{{ row.text }}</div>
    </template>
  </div>
</template>
