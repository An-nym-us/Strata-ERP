<script>
// Where a record's messages and activities stand on its form. In Studio they are not fetched.
import { t } from '@client/shared/texts.js'

export default {
  name: 'ChatterPanel',

  setup(_props, { expose }) {
    expose({})
    return { t }
  },
}
</script>

<template>
  <div class="chatter st-chatter">{{ t('Messages and activities of the record stand here.') }}</div>
</template>
