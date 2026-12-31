<script>
// The panel for the dashboard itself: its name, where it stands in the menu, who finds it, what they can choose on it, making another
// one out of it, and taking it away.
import { computed, defineAsyncComponent, ref } from 'vue'

import { attempt } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import PanelRoles from '../kit/PanelRoles.vue'
import PanelText from '../kit/PanelText.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import FilterLine from './FilterLine.vue'
import TakeDashboard from './TakeDashboard.vue'
import { isCounted } from './chosen.js'
import { MOST_FILTERS, useFilters } from './filters.js'
import { IN_APP, groupsToChoose, orderToChoose } from './standing.js'

export default {
  name: 'DashboardSettings',
  components: { AddFilter: defineAsyncComponent(() => import('./AddFilter.vue')), CopyDashboard: defineAsyncComponent(() => import('./CopyDashboard.vue')), FilterLine, PanelPart, PanelPick, PanelRoles, PanelText, StudioIcon, TakeDashboard },

  setup(_props, { expose }) {
    expose({})
    const board = useSide()
    const isLeaving = ref(false)
    const content = computed(() => board.draft.content)
    // A list gives back words, and a place can be a number: it goes by where it stands in the list.
    const places = computed(() => {
      const { place } = content.value
      const known = ['', ...board.places.map((one) => one.place)]
      return known.includes(place) ? known : [...known, place]
    })
    const choices = computed(() => places.value.map((place, at) => [at, place === '' ? t('By itself, on the home screen') : board.places.some((one) => one.place === place) ? board.placeName(place) : t('By itself, as its app is not there')]))
    const setPlace = (at) => board.sayAbout({ place: places.value[Number(at)], ...IN_APP })
    const standing = computed(() => board.standing(content.value))
    const groups = computed(() => groupsToChoose(content.value, standing.value))
    const hasGroups = computed(() => standing.value.isInApp && (standing.value.groups.length > 0 || !standing.value.isThere))
    const order = computed(() => orderToChoose(content.value, standing.value))
    const isNeighbourGone = computed(() => Boolean(content.value.after) && !standing.value.neighbour)
    const isDown = computed(() => board.record?.state === 'taken_down')
    const putBack = () => attempt(board.putBack)
    const filters = useFilters(board)
    const isAdding = ref(false)
    const canAdd = computed(() => board.items.some(isCounted) && filters.value.length < MOST_FILTERS)
    const isCopying = ref(false)
    const openCopy = (copy) => {
      isCopying.value = false
      location.hash = `#/dashboards/${copy}`
    }
    return { board, filters, isAdding, canAdd, isCopying, openCopy, isLeaving, content, places, choices, setPlace, standing, groups, hasGroups, order, isNeighbourGone, isDown, putBack, t }
  },
}
</script>

<template>
  <div v-if="isDown" class="st-warning"><p>{{ t('It was taken out of the menu, so nobody can open it.') }}</p><button type="button" class="st-button" @click="putBack">{{ t('Put it back') }}</button></div>
  <PanelText :label="t('Name')" :most="60" :model-value="content.name" @update:model-value="board.sayAbout({name: $event}, 'name')" />
  <PanelPick :label="t('Where it is found')" listed :model-value="places.indexOf(content.place)" :choices="choices" @update:model-value="setPlace" />
  <PanelPick v-if="hasGroups" :label="t('Under')" listed :model-value="groups.chosen" :choices="groups.choices" @update:model-value="board.sayAbout(groups.says[Number($event)])" />
  <PanelPick v-if="standing.isThere" :label="t('Its place there')" listed :model-value="order.chosen" :choices="order.choices" :hint="isNeighbourGone ? t('What it stood after is not there any more, so it is at the end.') : ''" @update:model-value="board.sayAbout(order.says[Number($event)])" />
  <p v-if="standing.isInApp" class="st-hint">{{ t('A new group is made with the app itself, in "Apps".') }} <a href="#/apps">{{ t('Open "Apps"') }}</a></p>
  <PanelPart :title="t('Who finds it')">
    <p v-if="board.areGone(content.roles)" class="st-warning">{{ board.nobody }}</p>
    <PanelRoles :model-value="content.roles" :roles="board.roles" :hint="t('Everybody who is logged in. If you add roles, only those who have one of them find it. Nobody gets a right they do not have.')" @update:model-value="board.sayAbout({roles: $event})" />
  </PanelPart>
  <PanelPart :title="t('What readers can choose')">
    <p v-if="!filters.length" class="st-hint">{{ t('A time or a customer, for example: whoever reads the dashboard chooses it once, and all tiles that follow show it.') }}</p>
    <FilterLine v-for="filter in filters" :key="filter.id" :filter="filter" />
    <button v-if="canAdd" type="button" class="st-button" @click="isAdding = true"><StudioIcon name="plus" /><span>{{ t('Add something to choose...') }}</span></button>
    <p v-else-if="!filters.length" class="st-hint">{{ t('Put a number, a chart or a list on the dashboard first.') }}</p>
  </PanelPart>
  <footer class="st-acts"><button type="button" class="st-button" @click="isCopying = true"><StudioIcon name="copy" /><b>{{ t('Make a copy...') }}</b></button><button type="button" class="st-button" @click="isLeaving = true"><StudioIcon name="trash" /><b>{{ t('Take it away...') }}</b></button></footer>
  <TakeDashboard v-if="isLeaving" @close="isLeaving = false" />
  <AddFilter v-if="isAdding" @close="isAdding = false" />
  <CopyDashboard v-if="isCopying" :dashboard="Number(board.address)" :called="content.name" @close="isCopying = false" @copied="openCopy" />
</template>
