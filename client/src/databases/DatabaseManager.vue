<script>
// The database manager screen: every database on the server as a card, with dialogs for what can be
// done with it. It only draws what it is given and passes the wish on; who may do what is the server's.
// `act(what, payload)` promises whether the server took it; only then the dialog closes. Payloads: create { name, login,
// password, masterPassword }; duplicate { database, name, silent, masterPassword }; backup { database, files, masterPassword };
// restore { file, name, copy, silent, masterPassword }; remove { database, name, masterPassword } with name as typed;
// change-password { current, password }. And the events open { database } and stop: the work under way is to end.
import { computed, ref } from 'vue'

import BackupDatabaseDialog from './BackupDatabaseDialog.vue'
import ChangePasswordDialog from './ChangePasswordDialog.vue'
import CreateDatabaseDialog from './CreateDatabaseDialog.vue'
import DuplicateDatabaseDialog from './DuplicateDatabaseDialog.vue'
import RemoveDatabaseDialog from './RemoveDatabaseDialog.vue'
import RestoreDatabaseDialog from './RestoreDatabaseDialog.vue'
import './databases.css'
import { canBeStopped, longestText } from './manager.js'
import { sizeText } from '../files/files.js'
import { staggerOf } from '../shared/motion.js'
import { oneAtATime } from '../shared/one-at-a-time.js'
import { t } from '../shared/texts.js'

const STATES = { ready: 'Ready', working: 'Working', broken: 'Cannot be opened', 'half-removed': 'Its removal was cut off: it can only be removed' }
const WORKING = {
  create: 'Creating...',
  duplicate: 'Copying...',
  backup: 'Backing up...',
  restore: 'Restoring...',
  remove: 'Removing...',
  open: 'Opening...',
  'change-password': 'Changing the master password...',
}

export default {
  name: 'DatabaseManager',
  components: { BackupDatabaseDialog, ChangePasswordDialog, CreateDatabaseDialog, DuplicateDatabaseDialog, RemoveDatabaseDialog, RestoreDatabaseDialog },

  props: {
    databases: { type: Array, required: true },
    busy: { type: Object, default: null },
    problem: { type: String, default: '' },
    act: { type: Function, required: true },
  },

  emits: ['open', 'stop'],

  setup(props, { emit, expose }) {
    expose({})
    const dialog = ref('')
    const target = ref(null)
    const taken = computed(() => props.databases.map((database) => database.name))
    const asking = ref(false) // the server has not said yet whether it takes the wish
    const locked = computed(() => Boolean(props.busy) || asking.value)
    const isBusy = (database) => Boolean(props.busy) && props.busy.name === database.name
    const whatText = (task) => (WORKING[task.what] ? t(WORKING[task.what]) : task.what || '')
    const hasTotal = (task) => Number.isFinite(Number(task.of)) && Number(task.of) > 0
    const progressOf = (task) => {
      if (!hasTotal(task)) {
        return 0
      }
      const done = Number(task.done) || 0
      return Math.max(0, Math.min(100, Math.round((done / Number(task.of)) * 100)))
    }
    const progressText = (task) => t('{0} of {1}', task.done, task.of)
    const stateText = (state) => t(STATES[state] || state)
    const canOpen = (database) => database.state === 'ready' && Boolean(database.address)
    const close = () => {
      dialog.value = ''
      target.value = null
    }
    const show = (what, database = null) => {
      if (locked.value) {
        return
      }
      target.value = database ? database.name : null
      dialog.value = what
    }
    const sent = oneAtATime(async (what, payload) => {
      if (await props.act(what, payload)) {
        close()
      }
    }, asking)
    const openDatabase = (database) => {
      if (!locked.value) {
        emit('open', { database: database.name })
      }
    }
    return { dialog, target, taken, locked, isBusy, whatText, hasTotal, progressOf, progressText, sizeText, stateText, canBeStopped, longestText, canOpen, close, show, sent, openDatabase, staggerOf, t }
  },
}
</script>

<template>
  <div class="databases-page">
    <main class="databases-frame">
      <header class="databases-head">
        <div class="databases-heading">
          <h1 class="title">{{ t('Databases') }}</h1>
          <p class="databases-lead muted">{{ t('The databases on this server, and what can be done with each.') }}</p>
        </div>
        <div v-if="databases.length" class="databases-tools">
          <button class="btn primary" type="button" :disabled="locked" @click="show('create')">{{ t('Create database') }}</button>
          <button class="btn" type="button" :disabled="locked" @click="show('restore')">{{ t('Restore database') }}</button>
          <button class="btn" type="button" :disabled="locked" @click="show('change-password')">{{ t('Change master password') }}</button>
        </div>
      </header>
      <p v-if="problem" class="databases-problem" role="alert">{{ problem }}</p>
      <p v-if="busy && busy.what === 'other'" class="databases-waiting muted" role="status">{{ t('Another installation that uses this PostgreSQL is working on one of its databases. Wait until it is done.') }}</p>
      <slot />
      <section v-if="!databases.length" class="databases-empty">
        <h2 class="empty-title">{{ t('No databases yet') }}</h2>
        <p class="muted">{{ t('Create the first one, or restore one from its backup.') }}</p>
        <button class="btn primary" type="button" :disabled="locked" @click="show('create')">{{ t('Create database') }}</button>
        <button class="btn" type="button" :disabled="locked" @click="show('restore')">{{ t('Restore database') }}</button>
      </section>
      <section v-else class="databases-grid" :aria-label="t('Databases')">
        <article v-for="(database, at) in databases" :key="database.name" class="database-card" :class="[database.state, {busy: isBusy(database)}]" :style="{'--i': staggerOf(at)}" :aria-busy="isBusy(database)">
          <header class="database-card-head">
            <div class="database-title">
              <h2>{{ database.name }}</h2>
              <span v-if="database.address" class="database-version">{{ database.address }}</span>
            </div>
            <span class="database-state" :class="database.state">{{ stateText(database.state) }}</span>
          </header>
          <dl v-if="database.size" class="database-facts">
            <dt>{{ t('Size of its records') }}</dt><dd>{{ sizeText(database.size) }}</dd>
          </dl>
          <div v-if="isBusy(database)" class="database-work" role="status">
            <div class="database-work-line">
              <span>{{ whatText(busy) }}</span>
              <span v-if="hasTotal(busy)" class="muted">{{ progressText(busy) }}</span>
              <span v-if="longestText(busy)" class="muted">{{ longestText(busy) }}</span>
              <button v-if="canBeStopped(busy)" class="btn quiet" type="button" :disabled="busy.stopping" @click="$emit('stop')">{{ busy.stopping ? t('Stopping...') : t('Stop') }}</button>
            </div>
            <div class="database-progress" :class="{unknown: !hasTotal(busy)}" role="progressbar" :aria-label="whatText(busy)" :aria-valuemin="0" :aria-valuemax="hasTotal(busy) ? Number(busy.of) : undefined" :aria-valuenow="hasTotal(busy) ? Number(busy.done) : undefined" :aria-valuetext="hasTotal(busy) ? progressText(busy) : undefined">
              <span class="database-fill" :style="hasTotal(busy) ? {width: `${progressOf(busy)}%`} : null" />
            </div>
          </div>
          <footer class="database-actions">
            <button class="btn primary" type="button" :disabled="locked || !canOpen(database)" @click="openDatabase(database)">{{ t('Open') }}</button>
            <button class="btn quiet" type="button" :disabled="locked || database.state === 'half-removed'" @click="show('duplicate', database)">{{ t('Duplicate') }}</button>
            <button class="btn quiet" type="button" :disabled="locked || database.state === 'half-removed'" @click="show('backup', database)">{{ t('Back up') }}</button>
            <span class="grow" />
            <button class="btn danger quiet" type="button" :disabled="locked" @click="show('remove', database)">{{ t('Remove') }}</button>
          </footer>
        </article>
      </section>
    </main>
    <CreateDatabaseDialog v-if="dialog === 'create'" :taken="taken" @create="sent('create', $event)" @close="close" />
    <DuplicateDatabaseDialog v-else-if="dialog === 'duplicate' && target" :source="target" :taken="taken" @duplicate="sent('duplicate', $event)" @close="close" />
    <BackupDatabaseDialog v-else-if="dialog === 'backup' && target" :source="target" @backup="sent('backup', $event)" @close="close" />
    <RestoreDatabaseDialog v-else-if="dialog === 'restore'" :taken="taken" @restore="sent('restore', $event)" @close="close" />
    <RemoveDatabaseDialog v-else-if="dialog === 'remove' && target" :source="target" @remove="sent('remove', $event)" @close="close" />
    <ChangePasswordDialog v-else-if="dialog === 'change-password'" @change-password="sent('change-password', $event)" @close="close" />
  </div>
</template>
