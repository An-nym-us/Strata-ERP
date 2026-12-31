<script>
// One page in the window with the pages (PagePicker.vue): its name, who sees it, and what can be done with it. All of that counts
// at once and is no step of undo. What can be done opens as a list under the page, so that nothing is cut off in the window. That it is
// to be taken down or deleted is only said (`down`, `remove`): it is asked about first (DeletePage.vue).
import { computed, nextTick, ref, watch } from 'vue'
import { StudioIcon, attempt, focus, notify, oneAtATime, t, useSide } from 'studio-kit'

import MenuSays from './MenuSays.vue'
import PageLock from './PageLock.vue'
import { isPrivate } from './opening.js'
import { subtitleOf } from './site-pages.js'

const LONGEST = 200 // letters of a name

export default {
  name: 'PageRow',
  directives: { focus },
  components: { MenuSays, PageLock, StudioIcon },
  // `shows`: 'acts' while what can be done with it is open, 'name' while it is renamed. `isNew`: a copy that was just made.
  props: { page: Object, shows: { type: String, default: '' }, isNew: Boolean },
  emits: ['chosen', 'show', 'copied', 'down', 'remove'],

  setup(props, { emit, expose }) {
    expose({})
    const site = useSide()
    const button = ref(null) // with the name, which opens the page
    const typed = ref('')
    const former = ref('') // what it was called before it was renamed here
    const busy = ref(false)
    watch(() => props.shows, (what) => what === 'name' && (typed.value = props.page.name), { immediate: true })
    const told = computed(() => [props.page.path ? '' : t('front page'), subtitleOf(props.page), props.page.is_unlisted && !isPrivate(props.page) ? t('hidden from search engines') : ''].filter(Boolean).join(' · '))
    // The keys go on from the name: what had the focus is not drawn any more.
    const close = async () => {
      emit('show', '')
      await nextTick()
      button.value?.focus()
    }
    const once = (work) => oneAtATime(() => attempt(work), busy)
    const keepName = once(async () => {
      const [name, was] = [typed.value.trim(), props.page.name]
      if (name && name !== was) {
        await site.renamePage(props.page, name, props.isNew)
        former.value = was
      }
      await close()
    })
    const copy = once(async () => emit('copied', await site.copyPage(props.page)))
    const putInFront = once(async () => {
      await site.putInFront(props.page)
      notify(t('This is the front page now.'), 'ok')
      await close()
    })
    const press = (event) => {
      const does = { F2: () => emit('show', 'name'), Delete: () => emit('remove') }[event.key]
      if (does) {
        event.preventDefault()
        does()
      }
    }
    // What is open here closes first, and the window with the next Escape.
    const giveUp = (event) => {
      if (props.shows) {
        event.stopPropagation()
        close()
      }
    }
    return { isPrivate, site, button, typed, former, busy, told, close, keepName, copy, putInFront, press, giveUp, LONGEST, t }
  },
}
</script>

<template>
  <li class="ws-row" :class="{shown: shows, now: site.page?.id === page.id}" @keydown.esc="giveUp">
    <form v-if="shows === 'name'" class="ws-row-name" @submit.prevent="keepName">
      <input v-focus type="text" :maxlength="LONGEST" :aria-label="t('What the page is called')" :value="typed" @focus="$event.target.select()" @input="typed = $event.target.value">
      <button type="submit" class="st-button" :disabled="busy" :title="t('Keep')" :aria-label="t('Keep')"><StudioIcon name="tick" /></button>
      <button type="button" class="quiet st-button" :title="t('Leave it as it was')" :aria-label="t('Leave it as it was')" @click="close"><StudioIcon name="x" /></button>
      <p v-if="!isNew" class="st-hint">{{ page.is_published ? t('Visitors see the new name at once. Links to the page go on working.') : t('Links to the page go on working.') }}{{ site.taken.length > 1 ? ` ${t('Its translations have to be written anew.')}` : '' }}</p>
    </form>
    <div v-else class="ws-row-head">
      <button ref="button" type="button" class="st-choice" :aria-current="site.page?.id === page.id ? 'page' : null" @click="$emit('chosen')" @keydown="press"><StudioIcon name="site" /><span>{{ page.name }}<small class="st-hint">{{ told }}</small></span><PageLock :page="page" /></button>
      <button type="button" class="quiet st-button" :class="{on: shows === 'acts'}" :title="t('More')" :aria-label="t('More about {0}', page.name)" :aria-expanded="shows === 'acts'" @click="$emit('show', shows ? '' : 'acts')"><StudioIcon name="more" /></button>
    </div>
    <div v-if="shows === 'acts'" class="ws-row-acts" role="group" :aria-label="t('What to do with {0}', page.name)">
      <button type="button" @click="$emit('show', 'name')"><StudioIcon name="pen" />{{ t('Rename') }}</button>
      <button type="button" :disabled="busy" @click="copy"><StudioIcon name="copy" />{{ t('Copy') }}</button>
      <a v-if="page.is_published" v-bind="site.visitLink(page)"><StudioIcon name="eye" />{{ t('Visit it') }}</a>
      <button v-if="page.path && !isPrivate(page)" type="button" :disabled="busy || !page.is_published" @click="putInFront"><StudioIcon name="star" />{{ t('Make it the front page') }}<small v-if="!page.is_published">{{ t('Publish it first.') }}</small></button>
      <button v-if="page.is_published || page.publish_at" type="button" :disabled="busy" @click="$emit('down')"><StudioIcon name="down" />{{ t('Take it down') }}</button>
      <button type="button" class="ws-hard" @click="$emit('remove')"><StudioIcon name="trash" />{{ t('Delete') }}</button>
    </div>
    <MenuSays :page="page" :former="former" />
  </li>
</template>
