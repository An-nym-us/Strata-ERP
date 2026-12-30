<script>
// The pictures that are on their way to the server, each with how far it is, or why it did not get there. `adding`: what
// useAdding gave.
import { t } from 'studio-kit'

export default {
  name: 'SendingLines',
  props: { adding: Object },

  setup(_props, { expose }) {
    expose({})
    return { t }
  },
}
</script>

<template>
  <p v-for="job in adding.jobs" :key="job.key" class="st-hint ws-sending"><span>{{ job.problem || job.name }}</span><progress v-if="!job.problem" :max="job.size" :value="job.sent" /><button v-if="job.problem" type="button" class="quiet st-button" @click="adding.again(job)">{{ t('Try again') }}</button><button type="button" class="quiet st-button" @click="adding.drop(job)">{{ job.problem ? t('Leave it') : t('Stop') }}</button></p>
</template>
