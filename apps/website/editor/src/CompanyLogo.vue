<script>
// The logo in the record of the company somebody works in, offered for their website. Nothing else of that record is asked for, and only
// with their own rights. One press takes it: a copy is added to the website's own pictures, so that a visitor never gets an address of the
// record, and a logo that is changed there does not change the website. Where there is none, or it cannot be read, nothing is offered.
import { computed, onMounted, reactive, ref } from 'vue'
import { api, attempt, oneAtATime, session, t, useSide } from 'studio-kit'

import SendingLines from './SendingLines.vue'
import { WHOLE } from './cutting.js'
import { addingPictures, cutOut, isUnknown, loadPicture } from './pictures.js'

export default {
  name: 'CompanyLogo',
  components: { SendingLines },
  props: { modelValue: String }, // the picture that is chosen, as a page calls it
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const site = useSide()
    const known = reactive({ logo: null, taken: '' }) // its file, and what a page calls the copy once it is there
    onMounted(async () => {
      const [id] = session.user?.allowed_company_ids || []
      if (id) {
        const { records } = await api.model('res.company', 'search', { domain: [['id', '=', id]], fields: ['logo'], limit: 1 }).catch(() => ({ records: [] }))
        known.logo = records[0]?.logo || null
      }
    })
    const adding = addingPictures(site, (name) => {
      known.taken = name
      emit('update:modelValue', name)
    })
    const readying = ref(false)
    const take = oneAtATime(
      () =>
        attempt(async () => {
          if (known.taken && !isUnknown(site.own, known.taken)) { // a copy that was deleted is made anew
            emit('update:modelValue', known.taken)
          } else if (!adding.jobs.length) {
            const picture = await loadPicture(`/api/files/${known.logo.id}/content`, t('Logo'))
            adding.add([await cutOut(picture, WHOLE, t('Logo'), true)])
          }
        }),
      readying,
    )
    const isChosen = computed(() => Boolean(known.taken) && known.taken === props.modelValue)
    return { adding, isChosen, known, readying, take, t }
  },
}
</script>

<template>
  <div v-if="known.logo" class="ws-company-logo">
    <button type="button" class="st-choice" :class="{on: isChosen}" :aria-pressed="isChosen" :disabled="readying" @click="take"><img :src="`/api/files/${known.logo.id}/small`" alt=""><span>{{ t('Your company’s logo') }}</span></button>
    <SendingLines :adding="adding" />
  </div>
</template>
