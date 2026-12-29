<script>
// What an AI agent may touch: a line for each app, with a box to look, to change and to delete.
import { appTitle, tick } from './agents.js'
import { t } from '../shared/texts.js'

export default {
  name: 'AgentTicks',
  props: { lines: Array },

  setup(_props, { expose }) {
    expose({})
    return { appTitle, tick, boxes: ['look', 'change', 'delete'], t }
  },
}
</script>

<template>
  <table class="agent-ticks">
    <thead><tr><th>{{ t('It may') }}</th><th>{{ t('look') }}</th><th>{{ t('change') }}</th><th>{{ t('delete') }}</th></tr></thead>
    <tbody>
      <tr v-for="line in lines" :key="line.app" :class="{on: line.look}">
        <td>{{ appTitle(line.app) }}<span class="agent-holds">{{ line.holds.join(', ') }}</span></td>
        <td v-for="what in boxes" :key="what"><input type="checkbox" :name="`agent-${line.app}-${what}`" :checked="line[what]" :aria-label="`${appTitle(line.app)}: ${t(what)}`" @change="tick(line, what, $event.target.checked)"></td>
      </tr>
    </tbody>
  </table>
</template>
