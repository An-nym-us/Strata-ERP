<script>
// What a role may do (`widget="role_rights"` on res.groups' access_summary), as the server worked
// it out: a line per kind of record with what the role may see, change, make and delete, then the
// rules that say which records it reaches. Only shown; what a role may do comes from the apps.
import { staggerOf } from '../shared/motion.js'
import { t } from '../shared/texts.js'

const OPERATIONS = [
  ['read', 'See'],
  ['write', 'Change'],
  ['create', 'Make'],
  ['unlink', 'Delete'],
]

export default {
  name: 'RoleRights',
  props: { value: Object },

  setup(_props, { expose }) {
    expose({})
    // 'yes', 'never' (forbidden: no other role of the user gives it back) or 'no'.
    const state = (line, operation) => ((line.never || []).includes(operation) ? 'never' : line[operation] ? 'yes' : 'no')
    return { OPERATIONS, state, staggerOf, t }
  },
}
</script>

<template>
  <div v-if="value" class="rights">
    <table v-if="value.models.length" class="grid rights-table">
      <thead>
        <tr><th>{{ t('Records') }}</th><th v-for="[operation, label] in OPERATIONS" :key="operation" class="rights-mark">{{ t(label) }}</th></tr>
      </thead>
      <tbody>
        <tr v-for="(line, at) in value.models" :key="line.model" class="record-row rights-row" :style="{'--i': staggerOf(at)}">
          <td :title="line.model">{{ line.name }}</td>
          <td v-for="[operation] in OPERATIONS" :key="operation" class="rights-mark" :class="state(line, operation)">
            <span v-if="state(line, operation) === 'yes'" :aria-label="t('Yes')">✓</span>
            <span v-else-if="state(line, operation) === 'never'" :title="t('Never: no other role gives this back.')" :aria-label="t('Never')">✕</span>
            <span v-else :aria-label="t('No')">–</span>
          </td>
        </tr>
      </tbody>
    </table>
    <p v-else class="muted">{{ t('This role allows nothing by itself.') }}</p>
    <p v-if="value.rest" class="muted">{{ t('And everything that no role is given: those records are the administrators\' own.') }}</p>
    <template v-if="value.rules.length">
      <div class="f-separator">{{ t('Which records it reaches') }}</div>
      <ul class="rights-rules">
        <li v-for="(rule, at) in value.rules" :key="at" :class="{never: rule.forbid}">
          <span class="rights-model">{{ rule.model }}</span>
          <span>{{ rule.forbid ? t('never: {0}', rule.text) : rule.text }}</span>
        </li>
      </ul>
    </template>
  </div>
</template>
