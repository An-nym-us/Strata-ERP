<script>
// The question before a page is deleted, or only taken down (`downOnly`): what leads to it, as the server says it, and whether that
// goes out of the menu as well. Only what was looked up can be deleted; what cannot be looked up can still be taken down.
import { computed, onMounted, reactive, ref } from 'vue'
import { DialogBox, PanelSwitch, StudioIcon, focus, notify, oneAtATime, t, useSide } from 'studio-kit'

import { readOld, written } from './site-pages.js'

export default {
  name: 'DeletePage',
  directives: { focus },
  components: { DialogBox, PanelSwitch, StudioIcon },
  // It says `gone` once visitors do not find the page any more, whoever deleted it or took it down.
  props: { page: Object, downOnly: Boolean },
  emits: ['close', 'gone'],

  setup(props, { emit, expose }) {
    expose({})
    const site = useSide()
    // `asked`: { id, places, isInMenu }, once it is known what leads there; `olds`: its old addresses, which end with it; `problem`: why
    // that could not be looked up.
    const known = reactive({ asked: null, olds: [], problem: '' })
    const show = (seen) => Object.assign(known, seen)
    const leavesMenu = ref(true)
    const title = computed(() => (props.downOnly ? t('Take "{0}" down?', props.page.name) : t('Delete "{0}"?', props.page.name)))
    const [looking, busy] = [ref(false), ref(false)]
    const look = oneAtATime(async () => {
      show({ asked: null, problem: '' })
      try {
        const [asked, olds] = await Promise.all([site.askRemoval(props.page), readOld([['page_id', '=', props.page.id]])])
        show({ asked, olds })
      } catch (failure) {
        await site.readPages().catch(() => [])
        show({ problem: failure.message })
      }
      if (!site.pages.some(({ id }) => id === props.page.id)) {
        notify(t('This page is not there any more.'))
        emit('gone')
      }
    }, looking)
    onMounted(look)
    // Does what was answered, `work` being told whether what leads there goes out of the menu, and says `done`.
    const answer = (work, done) => oneAtATime(async () => {
      try {
        await work(props.page, Boolean(known.asked?.isInMenu && leavesMenu.value))
      } catch (failure) {
        notify(failure.message)
        await look() // the question may be out of date, and the page gone
        return
      }
      notify(done(props.page.name), 'ok')
      emit('gone')
    }, busy)
    const remove = answer((page, leaves) => site.deletePage(page, known.asked, leaves), (name) => t('The page "{0}" is deleted.', name))
    const takeDown = answer(site.takeDown, (name) => t('Visitors do not find "{0}" any more. The page is still here.', name))
    return { title, known, leavesMenu, looking, busy, look, remove, takeDown, written, t }
  },
}
</script>

<template>
  <DialogBox :title="title" :busy="busy" @close="$emit('close')">
    <div class="ws-delete">
      <p v-if="downOnly">{{ t('Visitors will not find it any more. Your work and its history stay.') }}</p>
      <p v-if="!page.path" class="st-warning">{{ t('This is the front page: the first thing visitors see. Make another page the front page first, or they find nothing there.') }}</p>
      <div v-if="known.problem" class="st-warning" role="alert">{{ t('What leads there could not be looked up.') }} {{ known.problem }} <button type="button" class="st-button" @click="look">{{ t('Try again') }}</button></div>
      <p v-else-if="!known.asked" class="st-hint" role="status">{{ t('Looking at what leads there…') }}</p>
      <template v-else-if="known.asked.places.length"><p>{{ t('What leads there:') }}</p>
        <ul class="st-changes"><li v-for="place in known.asked.places" :key="place"><StudioIcon name="link" />{{ place }}</li></ul>
        <p>{{ t('These links then lead nowhere.') }}</p>
        <PanelSwitch v-if="known.asked.isInMenu" v-model="leavesMenu" :label="t('Take it out of the menu too')" :hint="t('The menu changes for everybody at once. The history of the website tells it.')" /></template>
      <p v-else>{{ t('No link on your website leads there.') }}</p>
      <p v-if="known.asked && known.olds.length">{{ t('Links to its old addresses end as well: {0}', known.olds.map((old) => written(old.path)).join(', ')) }}</p>
      <p class="st-hint">{{ downOnly ? t('Drafts of colleagues are not looked at.') : t('Its history goes too. This cannot be undone. Drafts of colleagues are not looked at.') }}</p>
    </div>
    <template #foot><button v-focus type="button" class="btn" :class="{primary: !downOnly}" :disabled="busy" @click="$emit('close')">{{ downOnly ? t('Cancel') : t('Keep it') }}</button>
      <button v-if="downOnly || page.is_published" type="button" class="btn" :class="{primary: downOnly}" :disabled="busy || looking" @click="takeDown">{{ downOnly ? t('Take it down') : t('Take it down instead') }}</button>
      <button v-if="!downOnly" type="button" class="btn danger" :disabled="busy || looking || !known.asked" @click="remove">{{ t('Delete it') }}</button></template>
  </DialogBox>
</template>
