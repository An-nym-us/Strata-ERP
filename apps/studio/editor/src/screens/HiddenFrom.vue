<script>
// The roles that do not see what is picked, whatever others they have: chips and a finder as for those it is kept to. Each is one change.
// Where a role went since, only administrators see the thing, until somebody says here what is to be.
import { computed, ref } from 'vue'

import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import PanelRoles from '../kit/PanelRoles.vue'
import { useSide } from '../kit/own-side.js'
import { hiddenRole, hidingWord, roleCalled, stateOfHidden } from '../kit/roles.js'
import { hiddenFor, withHidden } from './changes.js'

const MOST = 20 // as many as the server takes (MostRoles)

export default {
  name: 'HiddenFrom',
  directives: { focus },
  components: { DialogBox, PanelPart, PanelRoles },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const words = computed(() => hiddenFor(screen.homes, screen.picked))
    const nameOf = (word) => roleCalled(word, screen.roles)
    // The roles by the words that hide from them, and those that are gone by what is left of them.
    const roles = computed(() => {
      const there = screen.roles.filter((role) => role.never !== 'outside').map((role) => ({ key: hidingWord(role), name: role.name, never: role.never }))
      return [...there, ...words.value.filter((word) => !there.some((role) => role.key === word)).map((word) => ({ key: word, name: nameOf(word) }))]
    })
    const TOLD = {
      gone: (name) => t('The role {0} is not there any more. To be safe only administrators see this now. Take the role away here if everybody may see it, or choose another one.', name),
      new: (name) => t('The role {0} was taken away and is there again as a new role. Until you say so, only administrators see this.', name),
      setting: (name) => t('Whether people have the role {0} is a setting now. To be safe only administrators see this. Take the role away here if everybody may see it, or choose another one.', name),
    }
    const WHY_NOT = {
      everybody: (name) => t('Everybody who works here has the role {0}, so nobody would see this. Hide it instead.', name),
      setting: (name) => t('Whether people have the role {0} is a setting, so it cannot be hidden from them alone.', name),
    }
    const closed = computed(() =>
      words.value.map((word) => ({ word, state: stateOfHidden(word, screen.roles) })).filter((one) => one.state).map(({ word, state }) => ({ word, isNew: state === 'new', told: TOLD[state](nameOf(word)) })))

    const refused = ref('')
    const asking = ref(null) // { home, word, title }: whether everybody is to see again what is closed
    const say = (home, from, to) => {
      const next = (changes) => withHidden(changes, home, from, to)
      if (to) {
        screen.takeAway(next, 'roles')
      } else {
        screen.change(next)
      }
    }
    const hide = (word) => {
      const { name, never } = roles.value.find((role) => role.key === word)
      refused.value = WHY_NOT[never]?.(name) || (words.value.length >= MOST ? t('Something can be hidden from at most {0} roles.', MOST) : '')
      if (!refused.value) {
        say(screen.picked, '', word)
      }
    }
    const show = (word) => {
      refused.value = ''
      if (stateOfHidden(word, screen.roles)) {
        asking.value = { home: screen.picked, word, title: t('Show "{0}" to everybody again?', screen.nameNow(screen.picked)) }
      } else {
        say(screen.picked, word, '')
      }
    }
    const choose = (wanted) => {
      const more = wanted.find((word) => !words.value.includes(word))
      if (more) {
        hide(more)
      } else {
        show(words.value.find((word) => !wanted.includes(word)))
      }
    }
    // The role that has the name now, in the place of the one that went.
    const hideAgain = (word) => {
      const { key } = hiddenRole(word)
      say(screen.picked, word, hidingWord(screen.roles.find((role) => role.key === key)))
    }
    const answer = (isShown) => {
      const { home, word } = asking.value
      asking.value = null
      if (isShown) {
        say(home, word, '')
      }
    }
    return { words, roles, closed, refused, asking, choose, hideAgain, answer, nameOf, t }
  },
}
</script>

<template>
  <PanelPart :title="t('Hide it from some roles')" :folded="!words.length">
    <b>{{ t('Not for these roles') }}</b>
    <p class="st-hint">{{ t('People who have one of these roles do not see it, even if another of their roles shows it to them. A role built on one of them counts as well.') }}</p>
    <div v-for="one in closed" :key="one.word" class="st-warning">{{ one.told }}<button v-if="one.isNew" type="button" class="st-button" @click="hideAgain(one.word)">{{ t('Hide it from this role again') }}</button></div>
    <PanelRoles :model-value="words" :roles="roles" @update:model-value="choose" />
    <p v-if="refused" class="st-warning" role="alert">{{ refused }}</p>
    <p class="st-hint">{{ t('This only takes it off this screen. It does not lock the value: another screen, a search or an export may still show it.') }}</p>
  </PanelPart>
  <DialogBox v-if="asking" :title="asking.title" question middle @close="answer(false)">
    <p>{{ t('It was hidden from the role {0}.', nameOf(asking.word)) }}</p>
    <template #foot>
      <button type="button" class="btn" @click="answer(true)">{{ t('Show it to everybody') }}</button>
      <button v-focus type="button" class="btn primary" @click="answer(false)">{{ t('Leave it hidden') }}</button>
    </template>
  </DialogBox>
</template>
