<script>
// The panel for the page: what it is called, who sees it and from when on, what search engines and shared links say of it,
// and, for those who ask, its address and the ones it had.
import { computed, ref } from 'vue'
import { PanelPart, PanelSwitch, PanelText, StudioIcon, api, attempt, fromBox, notify, sure, t, toBox, useSide } from 'studio-kit'

import PictureChoice from './PictureChoice.vue'
import TranslatePage from './TranslatePage.vue'
import { newestAnswer } from './answers.js'
import { checkPage } from './page-check.js'

export default {
  name: 'PageSettings',
  components: { PanelPart, PanelSwitch, PanelText, PictureChoice, StudioIcon, TranslatePage },

  setup(_props, { expose }) {
    expose({})
    const site = useSide()
    // What is typed and not kept yet stays while another tab is looked at (side.js, `typed`).
    const box = (key, kept) => computed({ get: () => site.typed[key] ?? kept(), set: (words) => (site.typed[key] = words) })
    const name = box('name', () => site.page.name)
    const path = box('path', () => site.page.path || '')
    const moment = ref(site.page.publish_at ? toBox(site.page.publish_at) : '')
    const about = ref(null) // { description, picture, is_unlisted }, once they are read
    const description = box('description', () => (about.value && about.value.description) || '')
    const language = ref(null) // the one the page is being translated to
    const olds = ref([]) // the addresses it had: { id, path }
    const newestAbout = newestAnswer()
    const askAbout = (id) =>
      Promise.all([
        api.model('website.page', 'read', { ids: [id], fields: ['description', 'picture', 'is_unlisted'] }),
        api.model('website.forward', 'search', { domain: [['page_id', '=', id]], fields: ['path'], limit: 0 }),
      ])
    const readAbout = (id) =>
      newestAbout(askAbout(id), ([{ records: [known] }, forwards]) => {
        about.value = known
        olds.value = forwards.records
      })
    attempt(() => readAbout(site.page.id))
    // Changes something of the page that is open now, which may be another one when the answer comes (`work(id)`), and shows
    // it as it is then. What was typed in the boxes of `keys` is the page's own by that; what was typed there since is not.
    const change = (work, keys, said) => {
      const { page: { id }, typed: boxes } = site
      const typed = { ...boxes }
      return attempt(async () => {
        await work(id)
        await Promise.all([site.readPage(id), readAbout(id)])
        keys.filter((key) => boxes[key] === typed[key]).forEach((key) => delete boxes[key])
        notify(said, 'ok')
      })
    }
    // What stands here is the page's own, not part of what is drafted: it holds as soon as it is kept.
    const keep = (values) => change((id) => api.model('website.page', 'write', { ids: [id], values }), Object.keys(values), t('Kept.'))
    const found = computed(() => checkPage({ sections: site.draft.page.content.sections, footer: site.draft.shared.content.footer, pages: site.pages, nameOf: site.nameOf }))
    const putInFront = () => change((id) => api.call('website.page', [id], 'make_front_page', []), ['path'], t('This is the front page now.'))
    const takeDown = async () => {
      const { id } = site.page
      if (await sure(t('Take the page down? Visitors will not find it any more. Your work and its history stay.'), t('Take it down'))) {
        await attempt(async () => {
          await api.call('website.page', [id], 'take_down', [])
          await site.readPage(id)
          moment.value = ''
        })
      }
    }
    const unlist = (hidden) => keep({ is_unlisted: hidden })
    const setMoment = (text) => {
      moment.value = text
      return keep({ publish_at: text ? fromBox(text) : null })
    }
    const forgetOld = async (old) => {
      const { id } = site.page
      if (await sure(t('Forget the address "{0}"? Links to it will not find the page any more.', old.path || '/site'), t('Forget it'), true)) {
        await attempt(async () => {
          await api.model('website.forward', 'unlink', { ids: [old.id] })
          await readAbout(id)
        })
      }
    }
    return { site, language, found, name, path, moment, about, description, olds, keep, putInFront, takeDown, setMoment, unlist, forgetOld, t }
  },
}
</script>

<template>
  <TranslatePage v-if="language" :key="language.code" :language="language" @done="language = null" />
  <template v-else>
    <PanelPart :title="t('Name')">
      <PanelText v-model="name" :label="t('What the page is called')" />
      <button type="button" class="st-button" :disabled="!name.trim() || name.trim() === site.page.name" @click="keep({name: name.trim()})">{{ t('Keep') }}</button>
    </PanelPart>
    <PanelPart :title="t('Who sees it')">
      <p class="st-hint">{{ site.page.is_published ? t('Everybody, without logging in.') : site.whenSeen() || t('Nobody yet. Review and publish shows it to everybody.') }}</p>
      <div v-if="site.page.is_published" class="st-acts"><a class="st-button" :href="site.addressOf(site.page)" target="_blank" rel="noopener noreferrer"><StudioIcon name="eye" />{{ t('Visit it') }}</a>
        <button type="button" class="st-button" @click="takeDown">{{ t('Take it down') }}</button></div>
      <template v-else>
        <label class="st-row"><span class="st-label">{{ t('Show it only from') }}</span><input type="datetime-local" :value="moment" @change="setMoment($event.target.value)">
          <small>{{ t('Publish the page as usual. Visitors find it when the time has come.') }}</small></label>
        <button v-if="moment" type="button" class="st-button" @click="setMoment('')">{{ t('Do not wait') }}</button>
      </template>
      <p v-if="!site.page.path" class="st-hint">{{ t('This is the front page: the first thing visitors see.') }}</p>
      <button v-else-if="site.page.is_published" type="button" class="st-button" @click="putInFront"><StudioIcon name="site" />{{ t('Make it the front page') }}</button>
    </PanelPart>
    <PanelPart v-if="site.languages().length > 1" :title="t('In other languages')">
      <button v-for="one in site.languages().slice(1)" :key="one.code" type="button" class="st-choice" @click="language = one"><StudioIcon name="words" />{{ one.name }}</button>
    </PanelPart>
    <PanelPart v-if="about" :title="t('Search and sharing')">
      <PanelText v-model="description" long :label="t('What the page is about')" :placeholder="t('e.g. Guided bicycle tours for families, every weekend from May to October.')" :hint="t('A sentence or two. Search engines and shared links show it below the name.')" />
      <button type="button" class="st-button" :disabled="description.trim() === (about.description || '')" @click="keep({description: description.trim()})">{{ t('Keep') }}</button>
      <PictureChoice :label="t('Picture of a shared link')" :model-value="about.picture || ''" none only-added @update:model-value="keep({picture: $event})" />
      <PanelSwitch :label="t('Hide it from search engines')" :hint="t('Whoever has a link still opens it.')" :model-value="Boolean(about.is_unlisted)" @update:model-value="unlist" />
    </PanelPart>
    <PanelPart :title="found.length ? t('To look at ({0})', found.length) : t('To look at')" folded>
      <p v-if="!found.length" class="st-hint">{{ t('Nothing. Every link leads somewhere, every picture is described, and nothing is hidden.') }}</p>
      <template v-for="one in found" :key="one.said"><button v-if="one.section" type="button" class="st-choice" @click="site.pick(one.section, one.item)"><StudioIcon :name="one.icon" />{{ one.said }}</button><p v-else class="st-hint">{{ one.said }}</p></template>
    </PanelPart>
    <PanelPart :title="t('Advanced')" folded>
      <PanelText v-model="path" :label="t('Address')" :hint="t('What comes after /site/. It was made from the name. Once the page was published, links to its old address lead to the new one.')" />
      <button type="button" class="st-button" :disabled="path.trim() === (site.page.path || '')" @click="keep({path: path.trim()})">{{ t('Keep') }}</button>
      <div v-if="olds.length" class="st-row"><span class="st-label">{{ t('Old addresses that lead here') }}</span>
        <p v-for="old in olds" :key="old.id" class="ws-old"><span>/site{{ old.path ? `/${old.path}` : '' }}</span><button type="button" class="quiet st-button" :title="t('Forget it')" :aria-label="t('Forget the address {0}', old.path)" @click="forgetOld(old)"><StudioIcon name="x" :size="14" /></button></p></div>
    </PanelPart>
  </template>
</template>
