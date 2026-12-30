<script>
// The company picker in the bar, for someone with more than one company: tick the companies
// to work in (their records show), click a name to work in that one alone. The first ticked
// is the current company, where new records start. The server keeps the choice. A branch stands
// under its parent company; ticking a company ticks its branches too, as in Odoo.
import { computed } from 'vue'

import { session } from '../server/api.js'
import { alone, shownOf, ticked, treeOf } from './companies.js'
import { staggerOf } from '../shared/motion.js'
import { attempt, pictureOf, workIn } from '../shared/store.js'
import { t } from '../shared/texts.js'
import BarDrop from './BarDrop.vue'

export default {
  name: 'CompanyPicker',
  components: { BarDrop },

  setup(_props, { expose }) {
    expose({})
    const companies = computed(() => session.user.companies || [])
    const working = computed(() => session.user.allowed_company_ids || [])
    const shown = computed(() => shownOf(companies.value, working.value))
    const rows = computed(() => treeOf(companies.value, session.user.parent_companies || []))
    // Unticking it would leave nowhere to work.
    const stays = (company) => working.value.includes(company.id) && ticked(working.value, company.id, false, companies.value) === working.value
    const ask = async (ids) => (ids === working.value ? true : (await attempt(() => workIn(ids))) === true)
    const tick = async (company, { target }) => {
      if (!(await ask(ticked(working.value, company.id, target.checked, companies.value)))) {
        Object.assign(target, { checked: working.value.includes(company.id) }) // stayed here, or could not save: the box shows what is
      }
    }
    const only = (company) => ask(alone(company.id, companies.value))
    return { rows, stays, working, shown, tick, only, staggerOf, pictureOf, t }
  },
}
</script>

<template>
  <BarDrop class="bar-company" :title="t('Companies you work in')">
    <template #head><button class="bar-link" type="button" :title="t('Companies you work in')"><img v-if="pictureOf('res.company', working[0])" class="company-logo" :src="`/api/files/${pictureOf('res.company', working[0])}/small`" alt="">{{ shown.name }}<span v-if="shown.more" class="company-more">+{{ shown.more }}</span> ▾</button></template>
    <div class="company-title">{{ t('Companies you work in') }}</div>
    <div v-for="(company, at) in rows" :key="company.id" class="company-row" :class="{on: working.includes(company.id), above: !company.mine}" :style="{'--i': staggerOf(at), '--depth': company.depth}">
      <template v-if="company.mine">
        <input
          type="checkbox" :checked="working.includes(company.id)" :disabled="stays(company)"
          :aria-label="company.name" @change="tick(company, $event)"
        >
        <button class="company-name" type="button" :title="t('Work in {0} alone', company.name)" @click="only(company)">{{ company.name }}</button>
        <span v-if="working[0] === company.id" class="company-current">{{ t('current') }}</span>
      </template>
      <span v-else class="company-name">{{ company.name }}</span>
    </div>
    <div class="company-hint">{{ t('New records start in {0}.', shown.name) }}</div>
  </BarDrop>
</template>
