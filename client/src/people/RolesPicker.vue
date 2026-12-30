<script>
// A user's roles (`widget="roles"` on a many2many of res.groups): one line per heading with its
// levels to choose from, as Odoo does it, and a tick box for each role under no heading. A role
// that comes with a held one shows as held and says which role brings it.
import { computed, onMounted, reactive } from 'vue'

import { api } from '../server/api.js'
import { broughtBy, levelOf, roleLines, withLevel, withRole } from './roles.js'
import { attempt } from '../shared/store.js'
import { staggerOf } from '../shared/motion.js'
import { t } from '../shared/texts.js'

export default {
  name: 'RolesPicker',
  props: { field: Object, modelValue: Array, readonly: Boolean },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const data = reactive({ roles: [], headings: [], ready: false })
    const held = computed(() => props.modelValue || [])
    const parts = computed(() => roleLines(data.roles, data.headings))
    const brought = computed(() => broughtBy(data.roles, held.value))
    // A level of this heading the user has through another role, when they chose none themself.
    const comesWith = (line) => {
      const through = [...line.levels].reverse().find((role) => brought.value.has(role.id))
      return through && !levelOf(line, held.value) ? { role: through, from: brought.value.get(through.id) } : null
    }
    const choose = (line, event) => emit('update:modelValue', withLevel(line, held.value, Number(event.target.value)))
    const tick = (role, event) => emit('update:modelValue', withRole(held.value, role.id, event.target.checked))
    const fullName = (role) => (role.privilege_id ? `${role.privilege_id.name} / ${role.name}` : role.name)
    onMounted(() =>
      attempt(async () => {
        const [roles, headings] = await Promise.all([
          // asked once: the choices of a list that is open for a moment
          api.model(props.field.model, 'search', { domain: [], fields: ['name', 'privilege_id', 'sequence', 'comment', 'implied_ids'], limit: 0 }),
          // asked once: as above
          api.model('res.groups.privilege', 'search', { domain: [], fields: ['name', 'sequence'], limit: 0 }),
        ])
        data.roles = roles.records
        data.headings = headings.records
        data.ready = true
      }),
    )
    return { data, held, parts, brought, comesWith, choose, tick, fullName, levelOf, staggerOf, t }
  },
}
</script>

<template>
  <div v-if="data.ready" class="roles">
    <div v-for="(line, at) in parts.lines" :key="line.id" class="roles-line" :style="{'--i': staggerOf(at)}">
      <label class="f-label" :for="`role-line-${line.id}`">{{ line.name }}</label>
      <div class="f-value">
        <select :id="`role-line-${line.id}`" class="f-input" :value="levelOf(line, held)" :disabled="readonly" @change="choose(line, $event)">
          <option :value="0">{{ t('None') }}</option>
          <option v-for="role in line.levels" :key="role.id" :value="role.id" :title="role.comment || null">{{ role.name }}</option>
        </select>
        <small v-if="comesWith(line)" class="muted">{{ t('Has {0} through {1}.', comesWith(line).role.name, fullName(comesWith(line).from)) }}</small>
      </div>
    </div>
    <div v-if="parts.loose.length" class="roles-line roles-loose" :style="{'--i': staggerOf(parts.lines.length)}">
      <span class="f-label">{{ t('Other roles') }}</span>
      <div class="f-value roles-ticks">
        <label v-for="role in parts.loose" :key="role.id" class="roles-tick" :title="role.comment || null">
          <input type="checkbox" class="f-check" :checked="held.includes(role.id) || brought.has(role.id)" :disabled="readonly || brought.has(role.id)" @change="tick(role, $event)">
          <span>{{ role.name }}</span>
          <small v-if="brought.has(role.id)" class="muted">{{ t('comes with {0}', fullName(brought.get(role.id))) }}</small>
        </label>
      </div>
    </div>
  </div>
  <div v-else class="muted">{{ t('Cooking...') }}</div>
</template>
