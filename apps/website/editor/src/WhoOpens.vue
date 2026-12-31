<script>
// Whom the page that is open is for, in the panel for the page (PageSettings.vue). A choice counts at once: only showing a private page
// to everybody is asked about first, as that cannot be taken back once somebody read it. What the server refuses goes back to what it was.
import { computed, ref, watch } from 'vue'
import { DialogBox, PanelRoles, StudioIcon, attempt, focus, notify, t, useSide } from 'studio-kit'

import { EVERYBODY, PEOPLE, ROLES, WITH_LOGIN, isPrivate } from './opening.js'

// What is said once it is kept. What everybody could read before is known elsewhere, whoever may read it now.
const saidOf = (opens, wasPublic) => {
  if (!wasPublic || opens === EVERYBODY) {
    return t('Kept.')
  }
  return `${opens === PEOPLE ? t('Only people who log in open it now.') : t('Only people with these roles open it now.')} ${t('What was public before may still stand in search engines for a while.')}`
}

export default {
  name: 'WhoOpens',
  directives: { focus },
  components: { DialogBox, PanelRoles, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const site = useSide()
    const wanted = ref('') // what was chosen and is not kept yet: on its way, or roles while none is chosen
    const roles = ref(null) // those that were chosen and are not kept yet, by their numbers
    const asking = ref(null) // the page somebody is asked about before everybody sees it
    const busy = ref(false)
    const opens = computed(() => wanted.value || site.page.opens || EVERYBODY)
    const kept = computed(() => roles.value || site.keptTo || [])
    const mayGiveRoles = computed(() => Boolean(site.kit.roles))
    const choices = computed(() => [
      [EVERYBODY, t('Everybody'), ''],
      [PEOPLE, t('People who log in'), t('Everybody with a login here.')],
      [ROLES, t('People with certain roles'), mayGiveRoles.value ? t('Only who has one of these roles.') : t('An administrator chooses the roles.')],
    ])
    const goBack = () => {
      wanted.value = ''
      roles.value = null
    }
    watch(() => site.page?.id, goBack)
    // An answer that comes once another page is open changes nothing of what is chosen there.
    const keep = async (values) => {
      const { id, is_published: isPublished, opens: before } = site.page
      busy.value = true
      await attempt(async () => {
        await site.keepOpening(id, values)
        notify(saidOf(values.opens, isPublished && before === EVERYBODY), 'ok')
      })
      busy.value = false
      if (site.page?.id === id) {
        goBack()
      }
    }
    const choose = (value) => {
      if (value === EVERYBODY && isPrivate(site.page)) {
        goBack()
        wanted.value = value
        asking.value = site.page
      } else if (value === site.page.opens) {
        goBack()
      } else {
        wanted.value = value
        roles.value = null
        if (value !== ROLES) {
          keep({ opens: value })
        }
      }
    }
    // The first role makes the page one for roles; a page is never kept to none.
    const giveRoles = (ids) => {
      roles.value = ids
      if (ids.length) {
        keep({ opens: ROLES, role_ids: ids })
      }
    }
    const stayPrivate = () => {
      asking.value = null
      goBack()
    }
    const showToAll = () => {
      const isSame = asking.value.id === site.page?.id
      asking.value = null
      return isSame ? keep({ opens: EVERYBODY }) : goBack()
    }
    const copyLink = async () => {
      const link = `${location.origin}${site.addressOf(site.page)}${WITH_LOGIN}`
      try {
        await navigator.clipboard.writeText(link)
        notify(t('Copied. Who follows the link is asked to log in.'), 'ok')
      } catch {
        notify(t('The browser did not let it be copied. The link is: {0}', link))
      }
    }
    const question = computed(() => t('Show "{0}" to everybody?', asking.value?.name))
    return { site, opens, kept, choices, mayGiveRoles, asking, question, busy, choose, giveRoles, stayPrivate, showToAll, copyLink, isPrivate, EVERYBODY, ROLES, t }
  },
}
</script>

<template>
  <p v-if="!site.page.path" class="st-hint">{{ t('The front page is for everybody.') }}</p>
  <p v-else-if="site.page.opens === ROLES && !mayGiveRoles" class="st-hint">{{ t('For people with certain roles. An administrator can change that.') }}</p>
  <template v-else>
    <fieldset class="ws-opens" :disabled="busy"><legend class="st-label">{{ t('This page is for') }}</legend>
      <label v-for="[value, words, hint] in choices" :key="value"><input type="radio" name="ws-opens" :value="value" :checked="opens === value" :disabled="value === ROLES && !mayGiveRoles" @change="choose(value)"><span>{{ words }}<small v-if="hint">{{ hint }}</small></span></label>
      <small>{{ t('This holds as soon as you choose it.') }}</small></fieldset>
    <fieldset v-if="opens === ROLES" class="ws-opens" :disabled="busy">
      <PanelRoles :model-value="kept" :roles="site.kit.roles" :hint="t('Choose at least one role.')" @update:model-value="giveRoles" /></fieldset>
  </template>
  <template v-if="isPrivate(site.page)">
    <p class="st-hint">{{ t('Who edits the website always sees it.') }}</p>
    <button type="button" class="st-button" @click="copyLink"><StudioIcon name="link" />{{ t('Copy the link to send') }}</button>
  </template>
  <DialogBox v-if="asking" :title="question" @close="stayPrivate">
    <p>{{ t('Search engines may find it too.') }}</p>
    <template #foot><button type="button" class="btn" @click="showToAll">{{ t('Show it to everybody') }}</button>
      <button v-focus type="button" class="btn primary" @click="stayPrivate">{{ t('Keep it private') }}</button></template>
  </DialogBox>
</template>
