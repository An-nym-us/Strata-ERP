<script>
// The AI agents that work for a person: what each may touch, when it was last used, and a button that stops it at once.
// On one's own account one also makes them, changes what they may touch and reads what they did; with `user` they are
// another's, for whoever manages users, who can stop them.
import { computed, onMounted, reactive } from 'vue'

import { connectLine, tickLines, tickWords, ticked } from './agents.js'
import { api } from '../server/api.js'
import { endOfDay } from '../server/moments.js'
import { formatValue } from '../shared/format.js'
import { staggerOf } from '../shared/motion.js'
import { attempt, notify } from '../shared/store.js'
import { submitForm } from '../shared/submit-form.js'
import { t } from '../shared/texts.js'
import AgentDeeds from './AgentDeeds.vue'
import AgentTicks from './AgentTicks.vue'
import ShownOnce from '../shared/ShownOnce.vue'
import { focus } from '../shared/focus.js'

export default {
  name: 'AgentList',
  directives: { focus },
  components: { AgentDeeds, AgentTicks, ShownOnce },
  props: { user: { type: Number, default: 0 } },

  setup(props, { expose }) {
    expose({})
    // `asking`: 'new', or the agent whose ticks are changed; `reading`: the one whose deeds are open.
    const data = reactive({ agents: null, apps: [], asking: null, lines: [], name: '', until: '', password: '', made: '', madeId: 0, reading: 0, stopped: false, busy: false, problem: '' })
    const address = `${location.origin}/api/mcp`
    const load = () =>
      attempt(async () => {
        Object.assign(data, await (props.user ? api.agentsOf(props.user) : api.agents()))
      })
    const start = (what) => Object.assign(data, { asking: what, lines: tickLines(data.apps, what ? what.apps : []), name: '', until: '', password: '', made: '', problem: '' })
    const submit = async () => {
      const apps = ticked(data.lines)
      if (!apps.length) {
        data.problem = t('Tick what it may look at first.')
        return
      }
      await submitForm(data, async () => {
        if (data.asking === 'new') {
          const got = await api.makeAgent({ name: data.name.trim(), password: data.password, apps, ...(data.until ? { expiration: endOfDay(data.until) } : {}) })
          start(null)
          Object.assign(data, { made: got.key, madeId: got.id })
        } else {
          await api.changeAgent(data.asking.id, data.password, apps)
          notify(t('Changed: it counts from now on'), 'ok')
          start(null)
        }
        await load()
      })
    }
    // At once, without a question: that is what the button is for.
    const stop = async (agent) => {
      await attempt(async () => {
        await api.stopAgent(agent.id)
        notify(t('"{0}" is stopped: its key opens nothing any more', agent.name), 'ok')
        if (agent.id === data.madeId) {
          data.made = ''
        }
      })
      await load()
    }
    const shown = computed(() => data.agents.filter((agent) => data.stopped || !agent.stopped))
    const gone = computed(() => data.agents.filter((agent) => agent.stopped).length)
    const moment = (text) => formatValue(text, { type: 'datetime' }, 'minute')
    const day = (text) => formatValue(text, { type: 'datetime' }, 'day')
    onMounted(load)
    return { data, address, shown, gone, start, submit, stop, moment, day, tickWords, connectLine, staggerOf, t }
  },
}
</script>

<template>
  <div v-if="data.agents" class="agents two">
    <p v-if="!user" class="muted">{{ t('A program such as Claude can work for you here with a key of its own. It may never do more than you, and only what you tick.') }}</p>
    <p v-if="!data.agents.length" class="muted">{{ t('No agents.') }}</p>
    <ul v-else class="keys">
      <li v-for="(agent, at) in shown" :key="agent.id" class="agent" :class="{stopped: agent.stopped}" :style="{'--i': staggerOf(at)}">
        <div class="agent-line">
          <span class="agent-light" :class="{on: !agent.stopped}" />
          <b class="keys-name">{{ agent.name }}</b>
          <span class="muted">{{ agent.stopped ? t('stopped {0}', moment(agent.stopped)) : agent.last_used ? t('last used {0}', moment(agent.last_used)) : t('not used yet') }}</span>
          <button v-if="!agent.stopped" class="btn danger" type="button" @click="stop(agent)">{{ t('Stop') }}</button>
        </div>
        <div class="agent-may">
          <span v-for="one in agent.apps" :key="one.app" class="agent-chip">{{ tickWords(one) }}</span>
          <span v-if="agent.expiration_date" class="muted">{{ t('works until {0}', day(agent.expiration_date)) }}</span>
        </div>
        <div v-if="!user" class="two-acts">
          <button class="btn link" type="button" @click="data.reading = data.reading === agent.id ? 0 : agent.id">{{ t('What it did') }}</button>
          <button v-if="!agent.stopped" class="btn link" type="button" :disabled="data.busy" @click="start(agent)">{{ t('Change what it may touch') }}</button>
        </div>
        <AgentDeeds v-if="data.reading === agent.id" :agent="agent.id" />
      </li>
    </ul>
    <button v-if="gone" class="btn link" type="button" @click="data.stopped = !data.stopped">{{ data.stopped ? t('Hide the stopped ones') : t('Show the stopped ones ({0})', gone) }}</button>
    <template v-if="data.made">
      <ShownOnce :text="data.made" :hint="t('Copy the key now. It is shown this once.')" />
      <p class="muted">{{ t('The address to connect to:') }} <code class="two-key">{{ address }}</code></p>
      <p class="muted">{{ t('For Claude Code, in a terminal:') }}</p>
      <code class="agent-connect">{{ connectLine(address, data.made) }}</code>
    </template>
    <form v-if="data.asking" class="agent-form two-step" @submit.prevent="submit">
      <p v-if="data.asking !== 'new'"><b>{{ data.asking.name }}</b></p>
      <template v-else>
        <label class="entry-field">
          <span>{{ t('What to call it') }}</span>
          <input v-model="data.name" v-focus class="f-input" name="agent-name" type="text" maxlength="100" :placeholder="t('My assistant')" required>
        </label>
        <label class="entry-field">
          <span>{{ t('Works until') }}</span>
          <input v-model="data.until" class="f-input" name="agent-until" type="date">
        </label>
      </template>
      <AgentTicks :lines="data.lines" />
      <label class="entry-field">
        <span>{{ t('Your own password') }}</span>
        <input v-model="data.password" class="f-input" name="agent-password" type="password" autocomplete="current-password" required>
      </label>
      <p v-if="data.problem" class="entry-problem" role="alert">{{ data.problem }}</p>
      <div class="two-acts">
        <button class="btn primary" type="submit" :disabled="data.busy">{{ data.asking === 'new' ? t('Make the agent') : t('Save') }}</button>
        <button class="btn link" type="button" :disabled="data.busy" @click="start(null)">{{ t('Discard') }}</button>
      </div>
    </form>
    <button v-else-if="!user && data.apps.length" class="btn" type="button" :disabled="data.busy" @click="start('new')">{{ t('Make an agent') }}</button>
  </div>
</template>
