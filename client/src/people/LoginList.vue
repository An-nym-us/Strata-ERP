<script>
// Where somebody is logged in, as lines: the browser and system, the address, when it was last used, and a button
// that ends it. The one this page was asked with is marked, and has no button: logging out ends it. A browser they logged
// out in and asked to be trusted is a line too: it is asked for no code there until its date, or until it is taken away.
import { formatValue } from '../shared/format.js'
import { staggerOf } from '../shared/motion.js'
import { t } from '../shared/texts.js'

export default {
  name: 'LoginList',
  props: { logins: Array },
  emits: ['end'],

  setup(_props, { expose }) {
    expose({})
    const moment = (text) => formatValue(text, { type: 'datetime' }, 'minute')
    const day = (text) => formatValue(text.slice(0, 10), { type: 'date' })
    return { moment, day, staggerOf, t }
  },
}
</script>

<template>
  <p v-if="!logins.length" class="muted">{{ t('Not logged in anywhere.') }}</p>
  <ul v-else class="keys">
    <li v-for="(login, at) in logins" :key="login.id" class="keys-row" :style="{'--i': staggerOf(at)}">
      <span class="keys-name">{{ login.browser && login.system ? t('{0} on {1}', login.browser, login.system) : login.browser || login.system || t('Another program') }}</span>
      <span class="muted">{{ login.address ? `${login.address}, ` : '' }}{{ t('last used {0}', moment(login.last_seen)) }}<template v-if="login.trusted">, {{ t('asked for no code until {0}', day(login.trusted)) }}</template></span>
      <span v-if="login.this" class="saved-tick">{{ t('This one') }}</span>
      <button v-else class="btn danger quiet" type="button" @click="$emit('end', login)">{{ login.ended ? t('Trust no longer') : t('Log out') }}</button>
    </li>
  </ul>
</template>
