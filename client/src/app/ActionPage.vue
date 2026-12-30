<script>
// A window action on screen, by the trail in the address: its records in one of the views it
// offers (a list, a board, a chart ...), one of them in its form, or a record reached from there through a link (drawn from that model's own form).
// It also makes the breadcrumbs: one for each screen of the trail before the one shown.
import { computed, shallowRef, watch } from 'vue'
import { useRoute, useRouter } from 'vue-router'

import { session } from '../server/api.js'
import { savedFor } from '../search/saved.js'
import { bindAction, loadAction, loadActionViews, loadViews, nameOf } from '../shared/store.js'
import { activeOf, depthOfTrail, insteadIn, queryAbove, routeOf, screenOf, shownOf, trailOf, wayBack, withRecord } from '../shared/trail.js'
import { t } from '../shared/texts.js'
import FormView from '../forms/FormView.vue'
import SettingsView from '../settings/SettingsView.vue'

export default {
  name: 'ActionPage',
  components: { FormView, SettingsView },

  setup(_props, { expose }) {
    expose({})
    const route = useRoute()
    const router = useRouter()
    // What is on screen, and the language its views were read in: a screen is drawn anew only
    // once the views in a newly chosen language have arrived.
    const loaded = shallowRef(null) // { screen, lang, action, screens, shown: null | { model, id, screens, own } }
    const isOn = (screen, lang) => screenOf(route) === screen && session.lang === lang
    const problem = shallowRef('')
    const trail = computed(() => trailOf(route))

    // An address may name a model in place of an action (a link in a letter): it is called what the model is called.
    const namedAction = async (id) => {
      const action = await loadAction(id)
      return typeof id === 'string' ? { ...action, name: (await loadActionViews(action)).description } : action
    }

    // A settings model's action has no list and no records: its form is the Settings screen.
    const configures = (screens) => Boolean(screens.form && String(screens.form.attrs.class || '').split(' ').includes('oe_form_configuration'))
    // Reads what the screen of the trail `now` is drawn with, and puts it on once all of it is there.
    // review: two addresses opened one right after the other, and a login that ended meanwhile: that a late answer is never put on
    // over the newer screen, nor sends the person to a record they had already left
    const open = async (now, screen, lang) => {
      try {
        const named = await namedAction(now.action)
        const action = bindAction({ ...named, ...insteadIn(route.query) }, activeOf(now.from))
        // The actions of the screens above, for their names in the breadcrumbs.
        const places = []
        for (let at = now.from, query = queryAbove(route.query); at; at = at.from, query = queryAbove(query)) {
          places.unshift({ trail: at, instead: insteadIn(query) })
        }
        const above = await Promise.all(places.map(async (place) => ({ trail: place.trail, action: { ...(await namedAction(place.trail.action)), ...place.instead } })))
        const on = shownOf(now)
        // A list starts with the search the person chose for it, so their searches are known before it is drawn.
        const [screens] = await Promise.all([loadActionViews(action), on || action.view_mode[0] === 'form' ? null : savedFor(action.res_model)])
        // An action of a form alone has no list to come from: its form opens at once.
        if (!on && action.view_mode[0] === 'form' && !configures(screens)) {
          if (screenOf(route) === screen) {
            router.replace(routeOf(withRecord(now, action.res_id || 'new'), route.query))
          }
          return
        }
        let shown = null
        if (on && !(configures(screens) && on.model === '')) {
          // The action's own record uses the action's views; a linked one its model's form.
          shown = on.model ? { model: on.model, id: on.id, own: false, screens: await loadViews(on.model, [[false, 'form']]) } : { model: action.res_model, id: on.id, own: true, screens }
        }
        if (isOn(screen, lang)) {
          loaded.value = { screen, lang, action, screens, shown, above }
        }
      } catch (failure) {
        if (isOn(screen, lang)) { // a screen left meanwhile says nothing about the one chosen since
          loaded.value = null
          problem.value = failure.message
        }
      }
    }

    watch(
      () => [screenOf(route), session.lang],
      ([screen, lang]) => {
        const now = trailOf(route)
        if (!now) {
          return
        }
        problem.value = ''
        if (loaded.value && loaded.value.screen === screen && loaded.value.lang === lang) {
          return // back before the other screen had come: this one is still there, with what is being typed in it
        }
        open(now, screen, lang)
      },
      { immediate: true },
    )

    const isSettings = computed(() => Boolean(loaded.value) && configures(loaded.value.screens))

    // The screens before the one shown, each with where it leads: the action's list, then the
    // records the trail went through, by their names.
    const crumbs = computed(() => {
      const now = trail.value
      if (!loaded.value || !now) {
        return []
      }
      const out = []
      let depth = 0
      // `label` null: a screen no one opens by itself (the record the settings stand on).
      const add = (label) => {
        depth += 1
        if (label !== null && depth < depthOfTrail(now)) {
          out.push({ label, to: wayBack(now, depth, route.query) })
        }
      }
      const walk = (segment, action) => {
        add(action.name)
        if (segment.record && segment.record !== 'new') {
          add(isSettings.value && !segment.above ? null : nameOf(action.res_model, segment.record))
          segment.links.forEach((link) => add(nameOf(link.model, link.id)))
        }
      }
      loaded.value.above.forEach((one) => walk({ ...one.trail, above: true }, one.action))
      walk({ ...now, from: null }, loaded.value.action)
      return out
    })
    const VIEWS = { list: 'list-view', kanban: 'kanban-view', calendar: 'calendar-view', gantt: 'gantt-view', graph: 'graph-view', pivot: 'pivot-view', activity: 'activity-view' }
    // Until the next action has arrived the view of this one stays as it is: the address speaks of the other's already.
    const kind = computed((before) => {
      if (before && loaded.value && loaded.value.screen !== screenOf(route)) {
        return before
      }
      const kinds = loaded.value ? loaded.value.action.kinds : []
      const behind = route.query.v === 'list' && route.query.d // what a bar of a chart stands for
      return kinds.includes(route.query.v) || behind ? route.query.v : kinds[0] || 'list'
    })
    return { loaded, problem, trail, crumbs, isSettings, kind, VIEWS, t }
  },
}
</script>

<template>
  <div v-if="problem" class="empty"><p class="empty-title">{{ problem }}</p></div>
  <div v-else-if="!loaded" class="empty">{{ t('Cooking...') }}</div>
  <FormView
    v-else-if="loaded.shown" :key="`f${loaded.screen}${loaded.lang}`" :model="loaded.shown.model" :screens="loaded.shown.screens"
    :record-id="loaded.shown.id" :action="loaded.shown.own ? loaded.action : null" :trail="trail" :crumbs="crumbs"
  />
  <SettingsView v-else-if="isSettings" :key="`s${loaded.screen}${loaded.lang}`" :model="loaded.action.res_model" :screens="loaded.screens" :title="loaded.action.name" :trail="trail" />
  <component :is="VIEWS[kind]" v-else :key="kind + loaded.screen + loaded.lang" :kind="kind" :action="loaded.action" :screens="loaded.screens" :trail="trail" :crumbs="crumbs" />
</template>
