<script>
// The sheet a bug-menu entry opens: the fields the screen already has, the facts of the record a
// form holds, or the server's debug answer drawn as tables and view trees. Only debug-api.js asks
// the server; a refusal shows "Not available" and nothing else. Views are read here, not changed:
// that waits for Studio (the owner, 2026-12-19; the editor is on the branch shelf/xml-editor).
import { computed, ref, watch } from 'vue'

import { debugRecord, debugScreen } from './debug-api.js'
import {
  ACCESS_RIGHT_COLUMNS,
  ACTION_FIELD_COLUMNS,
  RECORD_RULE_COLUMNS,
  VIEW_FIELD_COLUMNS,
  accessRightRows,
  actionFieldRows,
  inheritedViews,
  recordFactFields,
  recordRuleRows,
  servedRecord,
  viewFieldRows,
} from './debug-panels.js'
import DialogBox from '../shared/DialogBox.vue'
import DebugTable from './DebugTable.vue'
import RecordFacts from './RecordFacts.vue'
import ViewTree from './ViewTree.vue'
import { t } from '../shared/texts.js'

// What one entry asks of the server: the debug screen answer, the debug record answer for a
// Settings person on a form, or nothing (the fields table and a form's record for anyone else).
async function askedAnswer(entry, screen, admin) {
  if (entry.key === 'fields') {
    return { kind: 'local' }
  }
  if (entry.key === 'record') {
    if (!admin) {
      return { kind: 'local' }
    }
    // Record data for people in Settings asks the server for the external id and values as kept;
    // everyone else draws only the record the form already holds, so no technical data is asked
    // on their behalf (DEBUG-MODE.md, sensitive data).
    const got = await debugRecord({ model: screen.model, id: screen.record ? screen.record.id : 0 })
    return { kind: 'record', got }
  }
  const got = await debugScreen({
    model: screen.model,
    viewType: screen.viewType,
    viewId: screen.viewId,
    actionId: screen.actionId,
  })
  return { kind: 'screen', got }
}

export default {
  name: 'DebugPanel',
  components: { DialogBox, DebugTable, RecordFacts, ViewTree },

  props: {
    entry: { type: Object, required: true }, // { key, label }
    screen: { type: Object, required: true }, // { model, viewType, viewId, actionId, fields, record }
    admin: Boolean,
  },

  emits: ['close'],

  setup(props, { expose }) {
    expose({})
    const loading = ref(false)
    const refused = ref(false)
    const problem = ref('')
    const answer = ref(null) // the debugScreen answer
    const kept = ref(null) // the debugRecord answer
    let turn = 0

    async function load() {
      turn += 1
      const mine = turn
      const {key} = props.entry
      refused.value = false
      problem.value = ''
      answer.value = null
      kept.value = null
      loading.value = key !== 'fields' && (key !== 'record' || props.admin)
      try {
        const got = await askedAnswer(props.entry, props.screen, props.admin)
        if (mine !== turn) {
          return
        }
        if (got.kind !== 'local') {
          if (got.got === null) {
            refused.value = true
          } else if (got.kind === 'record') {
            kept.value = got.got
          } else {
            answer.value = got.got
          }
        }
      } catch (failure) {
        if (mine === turn) {
          problem.value = failure.message || String(failure)
        }
      } finally {
        if (mine === turn) {
          loading.value = false
        }
      }
    }

    watch(
      () => [props.entry.key, props.screen.model, props.screen.viewId, props.screen.actionId, props.admin],
      load,
      { immediate: true },
    )

    const translated = (columns) => columns.map((column) => ({ ...column, label: t(column.label) }))
    const fieldsColumns = computed(() => translated(VIEW_FIELD_COLUMNS))
    const fieldsRows = computed(() => viewFieldRows(props.screen.fields))
    const factsRecord = computed(() => servedRecord(props.screen.record, kept.value))
    const factsFields = computed(() => recordFactFields(props.screen.fields))
    const actionColumns = computed(() => translated(ACTION_FIELD_COLUMNS))
    const actionRows = computed(() => actionFieldRows(answer.value && answer.value.action))
    const accessColumns = computed(() => translated(ACCESS_RIGHT_COLUMNS))
    const accessRows = computed(() => accessRightRows(answer.value && answer.value.access))
    const ruleColumns = computed(() => translated(RECORD_RULE_COLUMNS))
    const ruleRows = computed(() => recordRuleRows(answer.value && answer.value.rules))
    const inherited = computed(() => inheritedViews(answer.value))

    return {
      t,
      loading,
      refused,
      problem,
      answer,
      kept,
      fieldsColumns,
      fieldsRows,
      factsRecord,
      factsFields,
      actionColumns,
      actionRows,
      accessColumns,
      accessRows,
      ruleColumns,
      ruleRows,
      inherited,
    }
  },
}
</script>

<template>
  <DialogBox :title="entry.label" wide tall @close="$emit('close')">
    <div class="debug-panel">
      <p v-if="refused" class="debug-unavailable">{{ t('Not available') }}</p>
      <p v-else-if="problem" class="debug-problem" role="alert">{{ problem }}</p>
      <p v-else-if="loading" class="muted">{{ t('Cooking...') }}</p>
      <template v-else-if="entry.key === 'fields'">
        <DebugTable :columns="fieldsColumns" :rows="fieldsRows" />
      </template>
      <template v-else-if="entry.key === 'record'">
        <RecordFacts :record="factsRecord" :fields="factsFields" />
      </template>
      <template v-else-if="answer">
        <template v-if="entry.key === 'view'">
          <template v-if="answer.view">
            <p class="debug-view-name muted">{{ answer.view.name }} <code>#{{ answer.view.id }}</code></p>
            <div class="debug-view-head">
              <h3 class="debug-section-name">{{ t('View as written') }}</h3>
            </div>
            <ViewTree :arch="answer.view.arch || ''" />
            <template v-if="answer.view.combined">
              <h3 class="debug-inherited-name">{{ t('Finished view') }}</h3>
              <ViewTree :arch="answer.view.combined" />
            </template>
          </template>
          <p v-else class="debug-unavailable">{{ t('Not available') }}</p>
        </template>
        <template v-else-if="entry.key === 'combined'">
          <ViewTree v-if="answer.view" :arch="answer.view.combined || ''" />
          <p v-else class="debug-unavailable">{{ t('Not available') }}</p>
        </template>
        <template v-else-if="entry.key === 'inherited'">
          <p v-if="!inherited.length" class="muted">{{ t('No inherited views.') }}</p>
          <section v-for="one in inherited" :key="one.id" class="debug-inherited-view">
            <div class="debug-view-head">
              <h3 class="debug-inherited-name">{{ one.name }} <span class="debug-inherited-app muted">{{ one.app }}</span></h3>
            </div>
            <ViewTree :arch="one.arch" />
          </section>
          <template v-if="answer.view && answer.view.combined">
            <h3 class="debug-inherited-name">{{ t('Finished view') }}</h3>
            <ViewTree :arch="answer.view.combined" />
          </template>
        </template>
        <template v-else-if="entry.key === 'search'">
          <template v-if="answer.search">
            <p class="debug-view-name muted">{{ answer.search.name }} <code>#{{ answer.search.id }}</code></p>
            <ViewTree :arch="answer.search.arch || ''" />
            <template v-if="answer.search.combined && answer.search.combined !== answer.search.arch">
              <h3 class="debug-inherited-name">{{ t('Finished view') }}</h3>
              <ViewTree :arch="answer.search.combined" />
            </template>
          </template>
          <p v-else class="debug-unavailable">{{ t('Not available') }}</p>
        </template>
        <template v-else-if="entry.key === 'action'">
          <DebugTable v-if="answer.action" :columns="actionColumns" :rows="actionRows" />
          <p v-else class="muted">{{ t('This screen has no action.') }}</p>
        </template>
        <template v-else-if="entry.key === 'access'">
          <DebugTable :columns="accessColumns" :rows="accessRows" />
        </template>
        <template v-else-if="entry.key === 'rules'">
          <DebugTable :columns="ruleColumns" :rows="ruleRows" />
        </template>
      </template>
    </div>
  </DialogBox>
</template>
