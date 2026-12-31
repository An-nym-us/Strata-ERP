<script>
// The panel for the page: what it is called, who sees it and from when on, what search engines and shared links say of it,
// and, for those who ask, the page as a template, its address and the ones it had.
import { computed, ref } from 'vue'
import { PanelPart, PanelSwitch, PanelText, StudioIcon, api, attempt, fromBox, notify, sure, t, toBox, toServerText, useSide } from 'studio-kit'

import DeletePage from './DeletePage.vue'
import MenuSays from './MenuSays.vue'
import PictureChoice from './PictureChoice.vue'
import TranslatePage from './TranslatePage.vue'
import WhoOpens from './WhoOpens.vue'
import { newestAnswer } from './answers.js'
import { isPrivate, whoSees } from './opening.js'
import { readOld, written } from './site-pages.js'

// Forgets what was typed in the boxes of these keys, where it still says what it said when it was sent (`typed`).
const forget = (boxes, typed, keys) => keys.filter((key) => boxes[key] === typed[key]).forEach((key) => delete boxes[key])

export default {
  name: 'PageSettings',
  components: { DeletePage, MenuSays, PanelPart, PanelSwitch, PanelText, PictureChoice, StudioIcon, TranslatePage, WhoOpens },

  setup(_props, { expose }) {
    expose({})
    const site = useSide()
    // What is typed and not kept yet stays while another tab is looked at (side.js, `typed`).
    const box = (key, kept) => computed({ get: () => site.typed[key] ?? kept(), set: (words) => (site.typed[key] = words) })
    const name = box('name', () => site.page.name)
    const path = box('path', () => site.page.path || '')
    const moment = box('publish_at', () => (site.page.publish_at ? toBox(site.page.publish_at) : ''))
    const about = ref(null) // { picture, is_unlisted }, once they are read
    const description = box('description', () => site.page.description || '')
    const language = ref(null) // the one the page is being translated to
    const olds = ref([]) // the addresses it had: { id, path }
    const newestAbout = newestAnswer()
    const askAbout = (id) =>
      Promise.all([
        api.model('website.page', 'read', { ids: [id], fields: ['picture', 'is_unlisted'] }),
        readOld([['page_id', '=', id]]),
      ])
    const readAbout = (id) =>
      newestAbout(askAbout(id), ([{ records: [known] }, forwards]) => {
        about.value = known
        olds.value = forwards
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
        forget(boxes, typed, keys)
        notify(said, 'ok')
      })
    }
    // What stands here is the page's own, not part of what is drafted: it holds as soon as it is kept.
    const keep = (values) => change((id) => api.model('website.page', 'write', { ids: [id], values }), Object.keys(values), t('Kept.'))
    const calledBefore = ref('') // what it was called before it was renamed here
    const keepName = () => {
      calledBefore.value = site.page.name
      return keep({ name: name.value.trim() })
    }
    const found = computed(() => site.found())
    const putInFront = () => change((id) => api.call('website.page', [id], 'make_front_page', []), ['path'], t('This is the front page now.'))
    const leaving = ref(null) // { page, typed }: the one somebody is asked about before it is taken down, and what stands in its boxes
    const takeDown = () => (leaving.value = { page: site.page, typed: site.typed })
    const isDown = () => {
      delete leaving.value.typed.publish_at
      leaving.value = null
    }
    const template = box('template', () => site.page.name)
    const keepTemplate = () => {
      const { typed: boxes } = site
      const typed = { ...boxes }
      const called = template.value.trim()
      return attempt(async () => {
        const former = (await site.readTemplates()).find((one) => one.name === called)
        if (former && !(await sure(t('Replace the template "{0}"? New pages then begin with this one. Pages that are there stay as they are.', called), t('Replace it')))) {
          return
        }
        await site.keepTemplate(called, former)
        forget(boxes, typed, ['template'])
        notify(t('Kept. New pages can begin with it.'), 'ok')
      })
    }
    const unlist = (hidden) => keep({ is_unlisted: hidden })
    // The server keeps moments as texts that stand in the order of time.
    const isPast = () => Boolean(moment.value) && fromBox(moment.value) <= toServerText(Date.now())
    // What the box holds can be read, is still to come, and is not kept yet.
    const isNewMoment = () => ![null, site.page.publish_at].includes(fromBox(moment.value)) && !isPast()
    const keepMoment = () => (isPast() ? notify(t('This time is past. Choose a later one.')) : keep({ publish_at: fromBox(moment.value) }))
    const forgetMoment = () => {
      delete site.typed.publish_at
      return site.page.publish_at ? keep({ publish_at: null }) : null
    }
    const forgetOld = (old) => {
      const { id } = site.page
      return attempt(async () => (await site.forgetOld(old)) && readAbout(id))
    }
    const whoNow = () => {
      if (site.page.is_published) {
        return isPrivate(site.page) ? whoSees(site.page) : t('Everybody, without logging in.')
      }
      return site.whenSeen() || (isPrivate(site.page) ? t('Nobody yet. Review and publish shows it to those it is for.') : t('Nobody yet. Review and publish shows it to everybody.'))
    }
    return { isPrivate, whoNow, site, language, found, name, calledBefore, keepName, written, path, moment, about, description, olds, template, keep, keepTemplate, putInFront, leaving, takeDown, isDown, isPast, isNewMoment, keepMoment, forgetMoment, unlist, forgetOld, t }
  },
}
</script>

<template>
  <TranslatePage v-if="language" :key="language.code" :language="language" @done="language = null" />
  <template v-else>
    <PanelPart :title="t('Name')">
      <PanelText v-model="name" :label="t('What the page is called')" />
      <button type="button" class="st-button" :disabled="!name.trim() || name.trim() === site.page.name" @click="keepName">{{ t('Keep') }}</button>
      <MenuSays :page="site.page" :former="calledBefore" />
    </PanelPart>
    <PanelPart :title="t('Who sees it')">
      <p class="st-hint">{{ whoNow() }}</p>
      <WhoOpens />
      <div v-if="site.page.is_published" class="st-acts"><a class="st-button" v-bind="site.visitLink(site.page)"><StudioIcon name="eye" />{{ t('Visit it') }}</a>
        <button type="button" class="st-button" @click="takeDown">{{ t('Take it down') }}</button></div>
      <template v-else>
        <label class="st-row"><span class="st-label">{{ t('Show it only from') }}</span><input type="datetime-local" :value="moment" @input="moment = $event.target.value">
          <small>{{ t('Publish the page as usual. Visitors find it when the time has come.') }}</small></label>
        <p v-if="isPast()" class="st-warning" role="status">{{ t('This time is past. Choose a later one.') }}</p>
        <div v-if="moment || site.page.publish_at" class="ws-buttons"><button type="button" class="st-button" :disabled="!isNewMoment()" @click="keepMoment">{{ t('Keep') }}</button>
          <button type="button" class="st-button" @click="forgetMoment">{{ t('Do not wait') }}</button></div>
      </template>
      <p v-if="!site.page.path" class="st-hint">{{ t('This is the front page: the first thing visitors see.') }}</p>
      <button v-else-if="site.page.is_published && !isPrivate(site.page)" type="button" class="st-button" @click="putInFront"><StudioIcon name="site" />{{ t('Make it the front page') }}</button>
    </PanelPart>
    <PanelPart v-if="site.languages().length > 1" :title="t('In other languages')">
      <button v-for="one in site.languages().slice(1)" :key="one.code" type="button" class="st-choice" @click="language = one"><StudioIcon name="words" />{{ one.name }}</button>
    </PanelPart>
    <PanelPart v-if="isPrivate(site.page)" :title="t('Search and sharing')">
      <p class="st-hint">{{ t('No search engine and no shared link shows a private page.') }}</p>
    </PanelPart>
    <PanelPart v-else-if="about" :title="t('Search and sharing')">
      <PanelText v-model="description" long :label="t('What the page is about')" :placeholder="t('e.g. Guided bicycle tours for families, every weekend from May to October.')" :hint="t('A sentence or two. Search engines and shared links show it below the name.')" />
      <button type="button" class="st-button" :disabled="description.trim() === (site.page.description || '')" @click="keep({description: description.trim()})">{{ t('Keep') }}</button>
      <PictureChoice :label="t('Picture of a shared link')" :model-value="about.picture || ''" none only-added @update:model-value="keep({picture: $event})" />
      <PanelSwitch :label="t('Hide it from search engines')" :hint="t('Whoever has a link still opens it.')" :model-value="Boolean(about.is_unlisted)" @update:model-value="unlist" />
    </PanelPart>
    <PanelPart :title="found.length ? t('To look at ({0})', found.length) : t('To look at')" folded>
      <p v-if="!found.length" class="st-hint">{{ t('Nothing. Every link leads somewhere, every picture is described, and nothing is hidden.') }}</p>
      <template v-for="(one, at) in found" :key="`${at} ${one.said}`"><button v-if="one.go" type="button" class="st-choice" @click="one.go()"><StudioIcon :name="one.icon" />{{ one.said }}</button><p v-else class="st-hint">{{ one.said }}</p></template>
    </PanelPart>
    <PanelPart :title="t('As a template')" folded>
      <PanelText v-model="template" :label="t('What the template is called')" :hint="t('New pages can begin with it. It is a copy: this page stays as it is.')" />
      <button type="button" class="st-button" :disabled="!template.trim()" @click="keepTemplate">{{ t('Keep as a template') }}</button>
    </PanelPart>
    <PanelPart :title="t('Advanced')" folded>
      <PanelText v-model="path" :label="t('Address')" :hint="t('What comes after /site/. It was made from the name. Once the page was published, links to its old address lead to the new one.')" />
      <button type="button" class="st-button" :disabled="path.trim() === (site.page.path || '')" @click="keep({path: path.trim()})">{{ t('Keep') }}</button>
      <div v-if="olds.length" class="st-row"><span class="st-label">{{ t('Old addresses that lead here') }}</span>
        <p v-for="old in olds" :key="old.id" class="ws-old"><bdi dir="ltr">{{ written(old.path) }}</bdi><button type="button" class="quiet st-button" :title="t('Forget it')" :aria-label="t('Forget the address {0}', written(old.path))" @click="forgetOld(old)"><StudioIcon name="x" :size="14" /></button></p></div>
    </PanelPart>
    <DeletePage v-if="leaving" down-only :page="leaving.page" @close="leaving = null" @gone="isDown" />
  </template>
</template>
