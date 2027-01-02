<script>
// The line above every view of an action: its buttons (slot "left"), the windows its view leads to from there (alwaysThere,
// views/views.js), the search field with its filters, groupings and kept
// searches (SearchBox.vue), what the view counts (slot "right"), the buttons that switch views, and
// the gear: import and export everywhere, and what the view adds for the records picked in it.
// On a phone its buttons, and the gear while records are picked, stand in the bar at the bottom (LowBar.vue), the
// filters open as a sheet, and the views are chosen from one button.
import { computed, ref } from 'vue'

import { session } from '../server/api.js'
import { printing } from '../documents/printing.js'
import { theSearch } from './search.js'
import { device } from '../shared/device.js'
import { formatNumber } from '../server/moments.js'
import { t } from '../shared/texts.js'
import { alwaysThere, firstOrder, listColumns, offered } from '../views/views.js'
import ExportDialog from '../exchange/ExportDialog.vue'
import GearMenu from './GearMenu.vue'
import ImportDialog from '../exchange/ImportDialog.vue'
import LowBar from '../shared/LowBar.vue'
import { RouterLink } from 'vue-router'
import SearchBox from './SearchBox.vue'
import ViewIcon from './ViewIcon.vue'

export default {
  name: 'ControlPanel',

  components: {
    ExportDialog, GearMenu, ImportDialog, LowBar, RouterLink, SearchBox, ViewIcon,
  },

  // `shown`: where a list shows only some of what it finds, { count, ids(): asks for them }: then the gear puts those in a file, and no
  // others. `sorts`: what a phone, which shows no column heads to press, offers to sort by
  props: { crumbs: { type: Array, default: () => [] }, title: String, picked: { type: Array, default: () => [] }, acts: { type: Array, default: () => [] }, sorts: { type: Array, default: () => [] }, shown: { type: Object, default: null } },

  setup(props, { expose }) {
    expose({})
    const search = theSearch()
    const { action, kind, switchTo, live, reload } = search
    const names = { list: t('List'), kanban: t('Board'), graph: t('Chart'), pivot: t('Pivot'), calendar: t('Calendar'), gantt: t('Gantt'), activity: t('Activities') }
    const kinds = computed(() => search.kinds.map((each) => ({ kind: each, label: names[each] || each })))
    const views = computed(() => [{ title: '', items: kinds.value.map((one) => ({ label: one.label, kind: one.kind, on: one.kind === search.kind, run: () => search.switchTo(one.kind) })) }])
    const { list, may, documents, printers } = search.screens
    const ways = computed(() => alwaysThere(search.screens[search.kind], search.action.names))
    const dialog = ref('') // 'import' or 'export' while it is open
    const what = ref(null) // what is exported: the records picked, or all that the search finds
    const start = list ? listColumns(list, search.fields).map((column) => column.name) : []
    const exportThem = (ids) => {
      what.value = ids ? { ids } : { domain: search.domain(), order: search.view.order || (search.kind === 'list' && firstOrder(list)) || undefined }
      dialog.value = 'export'
    }
    const exportShown = async () => {
      const ids = await props.shown.ids()
      if (ids) {
        exportThem([...ids])
      }
    }
    const exportMost = computed(() => (props.shown ? { label: t('Export the {0} shown', formatNumber(props.shown.count)), run: exportShown } : { label: t('Export all'), run: () => exportThem(null) }))
    const listTitle = computed(() => (props.picked.length ? (props.shown ? t('The list') : t('All of them')) : ''))
    const gear = computed(() => [
      ...(props.picked.length ? [printing(search.action.res_model, documents, [...props.picked], printers)] : []),
      {
        title: props.picked.length ? t('The {0} picked', props.picked.length) : '',
        items: props.picked.length ? [...(session.user.may_export ? [{ label: t('Export'), run: () => exportThem([...props.picked]) }] : []), ...props.acts] : [],
      },
      {
        title: listTitle.value,
        items: [...(offered(list, may).create && session.user.may_import ? [{ label: t('Import records'), run: () => (dialog.value = 'import') }] : []), ...(session.user.may_export ? [exportMost.value] : [])],
      },
    ])
    const showThem = (ids) => {
      dialog.value = ''
      search.openWithin([['id', 'in', ids]], t('Imported'))
    }
    return { action, kind, switchTo, live, reload, device, ways, openFrom: search.openFrom, views, theKinds: kinds, dialog, what, start, gear, showThem, t }
  },
}
</script>

<template>
  <div class="cp">
    <div class="cp-left">
      <LowBar><slot name="left" /><button v-for="node in ways" :key="node.attrs.name" class="btn" type="button" :title="node.attrs.help || null" @click="openFrom(0, node.attrs.name)">{{ node.attrs.string }}</button></LowBar>
      <h1 class="crumbs title"><template v-for="(crumb, at) in crumbs" :key="at"><RouterLink class="crumb" :to="crumb.to">{{ crumb.label }}</RouterLink><span class="crumb-sep">/</span></template><span class="crumb-here">{{ title || action.name }}</span></h1>
      <LowBar v-if="$slots.after"><slot name="after" /></LowBar>
    </div>
    <SearchBox :sorts="sorts" />
    <div class="cp-right">
      <slot name="right" />
      <GearMenu v-if="device.phone && theKinds.length > 1" class="view-menu" :parts="views" :label="t('Views')"><ViewIcon :kind="kind" /></GearMenu>
      <div v-else-if="theKinds.length > 1" class="kinds" role="group">
        <button v-for="one in theKinds" :key="one.kind" class="kind" :class="{on: one.kind === kind}" type="button" :title="one.label" :aria-label="one.label" :aria-pressed="one.kind === kind" @click="switchTo(one.kind)"><ViewIcon :kind="one.kind" /></button>
      </div>
      <LowBar v-if="picked.length"><GearMenu :parts="gear" /></LowBar>
      <GearMenu v-else :parts="gear" />
    </div>
    <transition name="news"><button v-if="live.state.waiting !== null" class="btn news primary" type="button" @click="live.show()">↑ {{ live.state.waiting ? t('{0} new', live.state.waiting) : t('Show what changed') }}</button></transition>
    <ImportDialog v-if="dialog === 'import'" :model="action.res_model" :name="title || action.name" @close="dialog = ''" @saved="reload" @show="showThem" />
    <ExportDialog v-if="dialog === 'export'" :model="action.res_model" :name="title || action.name" :what="what" :count="what.ids ? what.ids.length : null" :start="start" @close="dialog = ''" />
  </div>
</template>
