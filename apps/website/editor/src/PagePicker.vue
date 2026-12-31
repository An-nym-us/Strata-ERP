<script>
// All pages of the website in one window: finding and opening one, what else is done with it (PageRow.vue), making a new one
// (NewPage.vue), and the menu that leads to them (MenuLines.vue).
import { computed, nextTick, onMounted, ref } from 'vue'
import { StudioIcon, attempt, finds, t, useSide } from 'studio-kit'

import DeletePage from './DeletePage.vue'
import FirstWebsite from './FirstWebsite.vue'
import MenuLines from './MenuLines.vue'
import NewPage from './NewPage.vue'
import OldAddresses from './OldAddresses.vue'
import PageRow from './PageRow.vue'
import './pages.css'

const MANY = 6 // pages from which on there is a box to search them
const NOTHING = { id: 0, what: '', isNew: false }

export default {
  name: 'PagePicker',
  components: { DeletePage, FirstWebsite, MenuLines, NewPage, OldAddresses, PageRow, StudioIcon },
  emits: ['chosen'],

  setup(_props, { expose }) {
    expose({})
    const site = useSide()
    const list = ref(null)
    const asked = ref('')
    const shown = ref(NOTHING) // what is open under one of the pages: { id, what: 'acts' or 'name', isNew: a copy just made }
    const leaving = ref(null) // { page, downOnly }: the one somebody is asked about before it is deleted or taken down
    const isFresh = ref(false) // nobody has touched the website yet
    onMounted(() =>
      attempt(async () => {
        await site.readPages()
        await site.readLanguages()
        await site.readTemplates()
        isFresh.value = await site.isFresh()
      }),
    )
    // The front page first, then by name.
    const pages = computed(() => [...site.pages].sort((one, other) => Boolean(one.path) - Boolean(other.path) || one.name.localeCompare(other.name)))
    const isLong = computed(() => pages.value.length >= MANY)
    const found = computed(() => pages.value.filter((page) => !isLong.value || finds(asked.value, page.name, page.path, page.path ? '' : t('front page'))))
    const show = ({ id }, what) => {
      shown.value = { id, what, isNew: false }
    }
    // A copy is shown with its name open to be typed, whatever was searched for.
    const nameCopy = (id) => {
      asked.value = ''
      shown.value = { id, what: 'name', isNew: true }
    }
    // The button that asked is not there any more, so the keys go on from the list.
    const forget = async () => {
      leaving.value = null
      shown.value = NOTHING
      await nextTick()
      list.value?.focus()
    }
    return { site, list, asked, shown, leaving, isFresh, pages, isLong, found, show, nameCopy, forget, t }
  },
}
</script>

<template>
  <div class="st-picker ws-picker">
    <FirstWebsite v-if="isFresh" fresh @chosen="$emit('chosen', $event)" />
    <div class="ws-picker-parts">
      <div class="ws-picker-part">
        <label v-if="isLong" class="st-find"><StudioIcon name="search" /><input type="search" :value="asked" :placeholder="t('Find a page')" :aria-label="t('Find a page')" @input="asked = $event.target.value"></label>
        <ul ref="list" class="ws-rows" tabindex="-1" :aria-label="t('Pages')">
          <PageRow v-for="page in found" :key="page.id" :page="page" :shows="shown.id === page.id ? shown.what : ''" :is-new="shown.id === page.id && shown.isNew" @chosen="$emit('chosen', String(page.id))" @show="(what) => show(page, what)" @copied="nameCopy" @down="leaving = {page, downOnly: true}" @remove="leaving = {page, downOnly: false}" />
        </ul>
        <p v-if="pages.length && !found.length" class="st-hint" role="status">{{ t('No page is called that.') }}</p>
        <NewPage @chosen="$emit('chosen', $event)" />
      </div>
      <div class="ws-picker-part">
        <MenuLines v-if="site.address" />
        <template v-else><h3>{{ t('Menu') }}</h3><p class="st-hint">{{ t('Open a page to arrange the menu.') }}</p></template>
        <OldAddresses />
      </div>
    </div>
    <FirstWebsite v-if="!isFresh" @chosen="$emit('chosen', $event)" />
    <DeletePage v-if="leaving" v-bind="leaving" @close="leaving = null" @gone="forget" />
  </div>
</template>
