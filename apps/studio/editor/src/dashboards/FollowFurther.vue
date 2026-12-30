<script>
// Choosing a field one link away that a tile follows a filter by: of the order a line belongs to, for example.
import { computed, onMounted, ref } from 'vue'

import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { t } from '@client/shared/texts.js'
import { finds } from '../kit/finding.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { furtherFields } from './filters.js'

const MOST_LISTED = 100 // at once: the rest is found by its name

export default {
  name: 'FollowFurther',
  directives: { focus },
  components: { DialogBox, StudioIcon },
  props: { filter: Object, model: String },
  emits: ['close', 'chosen'],

  setup(props, { expose }) {
    expose({})
    const title = computed(() => t('By what does it follow "{0}"?', props.filter.name))
    const offers = ref(null) // null while they are looked for
    const asked = ref('')
    const listed = computed(() => (offers.value || []).filter((one) => finds(asked.value, one.label)).slice(0, MOST_LISTED))
    onMounted(async () => {
      offers.value = await furtherFields(props.filter, props.model).catch(() => [])
    })
    return { title, offers, asked, listed, t }
  },
}
</script>

<template>
  <DialogBox :title="title" @close="$emit('close')">
    <div class="st-picker">
      <label class="st-find"><StudioIcon name="search" /><input v-model="asked" v-focus type="text" :placeholder="t('Find it by its name')"></label>
      <p v-if="!offers" class="st-hint">{{ t('Cooking...') }}</p>
      <p v-else-if="!listed.length" class="st-hint">{{ asked ? t('Nothing is called that.') : t('Nothing it is linked to has such a field.') }}</p>
      <div class="st-offers"><button v-for="one in listed" :key="one.name" type="button" class="st-choice" @click="$emit('chosen', one.name)">{{ one.label }}</button></div>
    </div>
  </DialogBox>
</template>
