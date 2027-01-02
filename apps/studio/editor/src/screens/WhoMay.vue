<script>
// Who may do what with the records of the screen, by their roles, in a window of its own: only to look at. Asked for anew each time it is
// opened. The marks are those the Settings show of one role (RoleRights.vue of the client).
import { ref, shallowRef } from 'vue'

import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'

export default {
  name: 'WhoMay',
  components: { DialogBox, PanelPart, StudioIcon },
  directives: { focus },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const isShown = ref(false)
    const told = shallowRef(null) // { records, alike, everybody, rules, roles, more }, as WhoMay.h says
    const problem = ref('')
    const show = async () => {
      told.value = null
      problem.value = ''
      isShown.value = true
      try {
        told.value = await screen.whoMay()
      } catch (failure) {
        problem.value = failure.message
      }
    }
    const DEEDS = [['read', t('See')], ['write', t('Change')], ['create', t('Make')], ['unlink', t('Delete')]]
    // 'never' (no other role gives it back), 'yes' or 'no'.
    const stateOf = (line, deed) => (line.never.includes(deed) ? 'never' : line[deed] ? 'yes' : 'no')
    // What people may do without any role stands first.
    const linesOf = ({ everybody, roles }) => [...(everybody ? [{ ...everybody, name: t('Everybody') }] : []), ...roles]
    return { isShown, told, problem, show, DEEDS, stateOf, linesOf, t }
  },
}
</script>

<template>
  <PanelPart :title="t('Who may do what')">
    <button type="button" class="st-button" @click="show"><StudioIcon name="eye" />{{ t('Show who may do what') }}</button>
  </PanelPart>
  <DialogBox v-if="isShown" :title="t('Who may do what')" wide @close="isShown = false">
    <p v-if="problem" class="st-warning">{{ problem }}</p>
    <p v-else-if="!told" class="st-hint">{{ t('Cooking...') }}</p>
    <p v-else-if="!told.records">{{ t('What this screen shows is not kept as records, so no role has rights on it.') }}</p>
    <template v-else>
      <p class="dialog-lead">{{ t('What each role may do with the records of this screen, wherever they are shown:') }}</p>
      <div class="lines-frame">
        <table class="grid rights-table st-who">
          <thead>
            <tr><th>{{ t('Role') }}</th><th v-for="[deed, label] in DEEDS" :key="deed" class="rights-mark">{{ label }}</th><th>{{ t('Which ones') }}</th></tr>
          </thead>
          <tbody>
            <tr v-for="(line, nth) in linesOf(told)" :key="nth">
              <td>{{ line.name }}</td>
              <td v-for="[deed] in DEEDS" :key="deed" class="rights-mark" :class="stateOf(line, deed)">
                <span v-if="stateOf(line, deed) === 'yes'" :aria-label="t('Yes')">✓</span>
                <span v-else-if="stateOf(line, deed) === 'never'" :title="t('Never: no other role gives this back.')" :aria-label="t('Never')">✕</span>
                <span v-else :aria-label="t('No')">–</span>
              </td>
              <td><p v-for="(rule, at) in line.rules" :key="at" class="st-who-rule" :class="{never: rule.forbid}">{{ rule.forbid ? t('never: {0}', rule.text) : rule.text }}</p></td>
            </tr>
          </tbody>
        </table>
      </div>
      <p v-if="told.more" class="st-hint">{{ t('There are more roles than are shown here.') }}</p>
      <p v-if="told.alike" class="st-hint">{{ t('There are other records of the same name. Some of the rules shown here may be about those.') }}</p>
      <template v-if="told.rules.length">
        <p>{{ t('For everybody, whatever their role:') }}</p>
        <ul class="st-who-rules"><li v-for="(rule, at) in told.rules" :key="at">{{ rule }}</li></ul>
      </template>
      <p>{{ t('Somebody with several roles may do what any of them allows, unless one of them says never.') }}</p>
      <p class="st-hint">{{ t('This is only to look at. Roles and their rights come with the apps. Who has which role is set in Settings, under Users.') }}</p>
    </template>
    <template #foot><button v-focus type="button" class="btn primary" @click="isShown = false">{{ t('Close') }}</button></template>
  </DialogBox>
</template>
