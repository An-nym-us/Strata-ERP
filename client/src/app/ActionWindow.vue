<script>
// The window over the screen that an action with the target "new" opens: a question with fields of its own, or a record. Its
// form is the model's, as on a page. Closing it reads the screen under it again, and what the form's button said to show next
// comes in its place (actions.js).
import { ref, watch } from 'vue'
import { useRoute } from 'vue-router'

import { followAction } from '../shared/actions.js'
import { state, sure } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { standingOn, withLink } from '../shared/trail.js'
import DialogBox from '../shared/DialogBox.vue'
import FormView from '../forms/FormView.vue'

export default {
  name: 'ActionWindow',
  components: { DialogBox, FormView },
  props: { shown: Object },

  // state.window
  setup(props, { expose }) {
    expose({})
    const route = useRoute()
    const form = ref(null)
    const close = () => (state.window = state.window === props.shown ? null : state.window)
    // Where what comes next is opened from: the record in the window, which its buttons are about. A question's record is
    // nobody's: there it is the screen under the window.
    const standing = () => {
      const { how, action, screens } = props.shown
      const id = form.value ? form.value.form.id : 0
      if (!id || screens.transient) {
        return how
      }
      const { trail, query = {} } = how
      return trail && how.id
        ? { ...how, id, trail: withLink(standingOn(trail, how.id), action.res_model, id) }
        : { ...how, id, trail: { action: action.res_model, record: id, links: [], from: null }, query: query.m ? { m: query.m } : {} }
    }
    const done = (next) => {
      const how = standing()
      close()
      return followAction(next, how)
    }
    // The cross, Escape and a press beside it: what was typed is not lost by a slip of the hand.
    const leave = async () => {
      if (!form.value || !form.value.dirty || (await sure(t('What you typed here and did not save is lost.'), t('Discard'), true))) {
        done()
      }
    }
    watch(() => route.path, close) // the screen it stood over is gone
    return { form, done, leave }
  },
}
</script>

<template>
  <DialogBox :title="shown.action.name" wide @close="leave">
    <FormView ref="form" in-window :model="shown.action.res_model" :screens="shown.screens" :record-id="shown.action.res_id || 0" :action="shown.action" @done="done" />
  </DialogBox>
</template>
