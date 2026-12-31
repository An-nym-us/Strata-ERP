<script>
// What is planned on a model's records, as a table: a line for each record, a column for each kind
// of activity, and in each place the soonest one, coloured by how near it is. A press on a place
// shows its activities, to tick off or change, or plans the first one there.
import { computed, onMounted, reactive, ref } from 'vue'

import { activityKinds, dueOf } from './chatter.js'
import { useDebugScreen } from '../debug/debug-screen.js'
import { useCount } from '../search/counting.js'
import { and } from '../shared/domain.js'
import { look } from './inbox.js'
import { device } from '../shared/device.js'
import { withCurrencies } from '../shared/money.js'
import { staggerOf } from '../shared/motion.js'
import { useSearch } from '../search/search.js'
import { attempt } from '../shared/store.js'
import { fieldNames } from '../views/views.js'
import { t } from '../shared/texts.js'
import { givenForLife } from '../shared/for-life.js'
import ActivityCard from './ActivityCard.vue'
import ActivityIcon from './ActivityIcon.vue'
import ActivityPlan from './ActivityPlan.vue'
import ControlPanel from '../search/ControlPanel.vue'
import FaceMark from '../shared/FaceMark.vue'
import FieldValue from '../fields/FieldValue.vue'
import ListPages from '../lists/ListPages.vue'
import PressCard from '../shared/PressCard.vue'
import RecordCount from '../search/RecordCount.vue'

const PAGE = 80 // records at a time
const TONES = ['late', 'today', 'planned']

export default {
  name: 'ActivityView',

  components: {
    ActivityCard, ActivityIcon, ActivityPlan, ControlPanel, FaceMark, FieldValue, ListPages, PressCard,
    RecordCount,
  },

  props: { action: Object, screens: Object, trail: Object, kind: String, crumbs: Array },

  setup(props, { expose }) {
    expose({})
    const { action, screens, kind: drawnAs } = givenForLife(props, 'action', 'screens', 'kind')
    const { fields } = screens
    const model = action.res_model
    useDebugScreen({
      model,
      viewType: drawnAs || 'activity',
      viewId: screens.ids?.[drawnAs || 'activity'] || 0,
      actionId: Number(action.id) || 0,
      fields,
    })
    // What stands under a record's name: the other fields the view names.
    const more = fieldNames(screens.activity).filter((name) => Object.hasOwn(fields, name) && name !== 'name')
    const search = useSearch(props)
    const { view, domain, keep, open } = search
    const data = reactive({ kinds: [], rows: [], ready: false })
    const { counted, read: count, show, all: countAll } = useCount(search.live.ask, model)
    const picked = ref(null) // the place pressed: { row, kind, at: { x, y }, adding }

    let asked = 0
    async function load() {
      asked += 1
      const turn = asked
      search.live.begin()
      const { ask } = search.live
      await attempt(async () => {
        const where = and(domain(), [['activity_ids', '!=', false]])
        const [kinds, found, number] = await Promise.all([
          activityKinds(),
          ask(model, 'search', { domain: where, fields: withCurrencies(more, fields), limit: PAGE, offset: view.offset }),
          count(where, view.offset + PAGE),
        ])
        if (turn !== asked) {
          return undefined // a later question is on its way
        }
        if (!found.records.length && view.offset > 0) {
          view.offset = 0 // the page that was shown no longer exists
          keep('replace')
          return load()
        }
        const ids = found.records.map((record) => record.id)
        const activities = ids.length ? (await ask(`${model}.activity`, 'search', { domain: [['res_id', 'in', ids]], fields: ['res_id', 'activity_type_id', 'summary', 'note', 'date_deadline', 'user_id'], limit: 0 })).records : []
        if (turn !== asked) {
          return undefined
        }
        // The soonest first, as the server orders them. Each says what its record is called.
        const rows = found.records.map((record) => ({ record, all: activities.filter((one) => one.res_id.id === record.id) }))
        rows.forEach((row) => (row.name = row.all.length ? row.all[0].res_id.name : `#${row.record.id}`))
        rows.sort((one, other) => String(one.all[0] && one.all[0].date_deadline).localeCompare(String(other.all[0] && other.all[0].date_deadline)))
        Object.assign(data, { kinds, rows, ready: true })
        show(number)
        return undefined
      })
    }
    search.follow(load, { busy: () => Boolean(picked.value) })
    const cell = (row, kind) => row.all.filter((one) => one.activity_type_id.id === kind.id)
    const toneOf = (one) => dueOf(one.date_deadline).tone
    // Under each kind's name: how many of those on screen are late, for today and for later.
    const sums = computed(() =>
      data.kinds.map((kind) => {
        const all = data.rows.flatMap((row) => cell(row, kind))
        return TONES.map((tone) => ({ tone, count: all.filter((one) => toneOf(one) === tone).length })).filter((part) => part.count)
      }),
    )
    const here = computed(() => (picked.value ? cell(data.rows.find((row) => row.record.id === picked.value.id) || { all: [] }, picked.value.kind) : []))

    const press = (event, row, kind) =>
      (picked.value = { id: row.record.id, name: row.name, kind, at: { x: event.clientX, y: event.clientY }, adding: !cell(row, kind).length })
    // After a change: read again, and the card goes once there is nothing left in its place.
    const changed = async () => {
      picked.value.adding = false
      await load()
      look()
      if (!here.value.length) {
        picked.value = null
      }
    }
    onMounted(load)
    const turn = (by) => {
      view.offset = Math.max(0, view.offset + (by * PAGE))
      keep()
      return load()
    }
    const earlier = computed(() => view.offset > 0)
    const later = computed(() => counted.more || view.offset + data.rows.length < counted.count)
    const mayChange = screens.may.write
    return { device, earlier, later, data, more, fields, model, view, picked, sums, here, mayChange, cell, toneOf, dueOf, press, changed, open, turn, staggerOf, counted, countAll, t }
  },
}
</script>

<template>
  <div class="list-page">
    <ControlPanel :crumbs="crumbs"><template #right>
      <span class="pager"><span class="pager-text">{{ counted.count ? view.offset + 1 : 0 }}-{{ view.offset + data.rows.length }} / <RecordCount :count="counted.count" :more="counted.more" :action="action" @all="countAll" /></span>
        <ListPages v-if="!device.phone" short :prev="earlier" :next="later" @turn="turn" /></span>
    </template></ControlPanel>
    <div v-if="!data.ready" class="empty">{{ t('Cooking...') }}</div>
    <div v-else-if="!data.rows.length" class="sheet-table"><div class="empty in-table"><p class="empty-title">{{ t('Nothing is planned on these records.') }}</p></div></div>
    <div v-else class="sheet-table">
      <table class="act-grid grid">
        <thead><tr><th /><th v-for="(column, at) in data.kinds" :key="column.id" class="act-col"><span class="act-col-name"><ActivityIcon :icon="column.icon" />{{ column.name }}</span>
          <span class="act-sum"><i v-for="part in sums[at]" :key="part.tone" :class="part.tone" :style="{flexGrow: part.count}" :title="part.count">{{ part.count }}</i></span></th></tr></thead>
        <tbody>
          <tr v-for="(row, at) in data.rows" :key="row.record.id" class="record-row" :style="{'--i': staggerOf(at)}">
            <td class="act-record" @click="open(row.record.id, data.rows.map((one) => one.record.id))"><b>{{ row.name }}</b><span v-for="name in more" :key="name" class="muted"><FieldValue :field="fields[name]" :value="row.record[name]" :record="row.record" /></span></td>
            <td v-for="column in data.kinds" :key="column.id" class="act-place">
              <button v-if="cell(row, column).length" class="act-cell" :class="toneOf(cell(row, column)[0])" type="button" :title="cell(row, column)[0].summary || column.name" @click="press($event, row, column)"><span>{{ dueOf(cell(row, column)[0].date_deadline).text }}</span><FaceMark :id="cell(row, column)[0].user_id.id" :name="cell(row, column)[0].user_id.name" model="res.users" /><span v-if="cell(row, column).length > 1" class="act-more">+{{ cell(row, column).length - 1 }}</span></button>
              <button v-else-if="mayChange" class="act-cell none" type="button" :aria-label="t('Plan it')" @click="press($event, row, column)">+</button>
            </td>
          </tr>
        </tbody>
      </table>
    </div>
    <nav v-if="device.phone && (earlier || later)" class="cards-pages" :aria-label="t('Pages')"><ListPages short :prev="earlier" :next="later" @turn="turn" /></nav>
    <PressCard class="act-popover" :at="picked && picked.at" :name="picked ? `${picked.id}/${picked.kind.id}` : ''" :title="picked ? picked.name : ''" @close="picked = null">
      <template v-if="picked">
        <ActivityCard v-for="one in here" :id="picked.id" :key="one.id" :model="model" :activity="one" :icon="picked.kind.icon" :may="mayChange" @changed="changed" />
        <ActivityPlan v-if="picked.adding" :id="picked.id" :model="model" :kind="picked.kind.id" @done="changed" @cancel="picked = null" />
        <button v-else-if="mayChange" class="btn quiet" type="button" @click="picked.adding = true">+ {{ t('Plan another') }}</button>
      </template>
    </PressCard>
  </div>
</template>
