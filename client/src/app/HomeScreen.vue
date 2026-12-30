<script>
// Where a session starts: every app the server sent a menu of (those that are
// this user's), as a grid of icons over the whole screen. Typing anywhere on it
// starts a search that narrows the grid, as in Odoo Enterprise; Enter opens the
// first, Escape ends it. Behind it the person's background (HomeBackground),
// which the small picture button at the bottom right changes (HomeLook).
import { computed, nextTick, onBeforeUnmount, onMounted, ref } from 'vue'
import { useRouter } from 'vue-router'

import { session } from '../server/api.js'
import { followMenu } from '../shared/actions.js'
import { staggerOf } from '../shared/motion.js'
import appsIcon from './apps.svg'
import HomeBackground from './HomeBackground.vue'
import HomeLook from './HomeLook.vue'
import { firstDeed, menuRoute, state } from '../shared/store.js'
import { t } from '../shared/texts.js'
import AppIcon from '../shared/AppIcon.vue'

export default {
  name: 'HomeScreen',
  components: { AppIcon, HomeBackground, HomeLook },

  setup(_props, { expose }) {
    expose({})
    const router = useRouter()
    const typed = ref('')
    const all = computed(() =>
      [
        ...state.menus.map((menu) => ({ menu, to: menuRoute(menu, menu.id), deed: firstDeed(menu) })).filter((app) => app.to || app.deed),
        // For who administers the database: which apps there are (AppsScreen.vue).
        ...(session.user && session.user.is_admin ? [{ menu: { id: 'apps', name: t('Apps'), icon: appsIcon }, to: { name: 'apps' } }] : []),
      ],
    )
    const apps = computed(() => {
      const wanted = typed.value.trim().toLowerCase()
      return wanted ? all.value.filter((app) => app.menu.name.toLowerCase().includes(wanted)) : all.value
    })
    const open = ({ menu, to, deed }) => (to ? router.push(to) : followMenu(deed, menu.id))
    const openFirst = () => {
      if (apps.value.length) {
        open(apps.value[0])
      }
    }
    // Opens the search box with `letter` typed (none for the Search button) and puts the caret in it.
    const searchBox = ref(null)
    const searching = ref(false)
    const beginSearch = (letter) => {
      typed.value = letter
      searching.value = true
      nextTick().then(() => {
        if (searchBox.value) {
          searchBox.value.focus()
          searchBox.value.setSelectionRange(typed.value.length, typed.value.length)
        }
      })
    }
    // The button a finger uses; it opens the same search that typing starts on a computer.
    const openSearch = () => {
      if (searching.value) {
        if (searchBox.value) {
          searchBox.value.focus()
        }
        return
      }
      beginSearch('')
    }
    // A key that types a letter, anywhere but in a field or the edit panel, starts the search with that letter.
    const startSearch = (event) => {
      const inField = event.target && event.target.closest && event.target.closest('input, textarea, select, [contenteditable], .home-look')
      if (searching.value || inField || event.ctrlKey || event.metaKey || event.altKey || event.key.length !== 1 || !event.key.trim()) {
        return
      }
      event.preventDefault()
      beginSearch(event.key)
    }
    const stopSearch = () => {
      typed.value = ''
      searching.value = false
    }
    onMounted(() => window.addEventListener('keydown', startSearch))
    onBeforeUnmount(() => window.removeEventListener('keydown', startSearch))
    const editing = ref(false)
    const preview = ref(null) // what the edit panel shows while a choice is not saved yet
    const look = computed(() => preview.value || (session.user && session.user.settings && session.user.settings.home) || null)
    const closeLook = () => {
      editing.value = false
      preview.value = null
    }
    return { all, apps, typed, open, openFirst, searchBox, searching, openSearch, stopSearch, staggerOf, editing, preview, look, closeLook, t }
  },
}
</script>

<template>
  <HomeBackground :look="look" />
  <button class="home-edit" type="button" :title="t('Home screen background')" :aria-label="t('Home screen background')" :aria-expanded="editing" @click="editing = !editing">
    <svg viewBox="0 0 20 20" width="18" height="18" aria-hidden="true"><g fill="none" stroke="currentColor" stroke-width="1.6" stroke-linejoin="round">
      <rect x="2" y="3.5" width="16" height="13" rx="2.5" /><path d="M2.5 14l4.5-4.5 3.5 3.5 2.5-2.5 4.5 4.5" /><circle cx="13.5" cy="7.5" r="1.4" />
    </g></svg>
  </button>
  <HomeLook v-if="editing" @preview="preview = $event" @close="closeLook" />
  <div v-if="all.length" class="home">
    <transition name="fade">
      <input v-if="searching" ref="searchBox" v-model="typed" class="home-search" type="search" :aria-label="t('Search...')" @keyup.enter="openFirst" @keydown.esc="stopSearch" @blur="typed || stopSearch()">
    </transition>
    <button class="home-search-button" type="button" :aria-label="t('Search...')" @click="openSearch">
      <svg viewBox="0 0 20 20" width="18" height="18" aria-hidden="true"><g fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round"><circle cx="8.5" cy="8.5" r="5.5" /><path d="M13 13l4.5 4.5" /></g></svg>
      <span>{{ t('Search') }}</span>
    </button>
    <div class="home-grid">
      <component :is="app.to ? 'router-link' : 'button'" v-for="(app, at) in apps" :key="app.menu.id" class="home-app" :style="{'--i': staggerOf(at, 45)}" v-bind="app.to ? {to: app.to} : {type: 'button', onClick: () => open(app)}">
        <AppIcon class="home-icon" :icon="app.menu.icon" :name="app.menu.name" />
        <span class="home-name">{{ app.menu.name }}</span>
      </component>
    </div>
    <p v-if="!apps.length" class="home-none">{{ t('No records match.') }}</p>
  </div>
  <div v-else class="empty">
    <p class="empty-title">{{ t('There is nothing here for you yet.') }}</p>
  </div>
</template>
