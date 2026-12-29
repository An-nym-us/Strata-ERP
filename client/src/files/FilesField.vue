<script>
// The files of a record: a tile for each, to look at, keep or take off, and a place to add more by
// choosing them or dropping them. While one is on its way its tile shows how far it is.
// `several` is off for a field that holds one file: adding another takes its place.
import { computed, inject, onBeforeUnmount, onMounted, watch } from 'vue'

import { addressOf, look, sizeText, useAdding, useDropping } from './files.js'
import { t } from '../shared/texts.js'
import FileThumb from './FileThumb.vue'

export default {
  name: 'FilesField',
  components: { FileThumb },
  props: { modelValue: Array, several: Boolean, readonly: Boolean, hint: String },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const form = inject('form', null)
    const files = computed(() => props.modelValue || [])
    let added = [] // arrived, and not in the value yet: the parent takes a moment to give it back
    watch(files, (now) => (added = added.filter((one) => !now.some((other) => other.id === one.id))))
    const keep = (file) => {
      added = props.several ? [...added, file] : [file]
      emit('update:modelValue', props.several ? [...files.value, ...added] : added)
    }
    const adding = useAdding(keep)
    const add = (list) => !props.readonly && adding.add(props.several ? [...list] : [...list].slice(0, 1))
    const choose = (event) => {
      add(event.target.files)
      event.target.value = ''
    }
    const remove = (file) => emit('update:modelValue', files.value.filter((one) => one.id !== file.id))
    const dropping = useDropping(add)
    // Saving waits for what is on its way.
    const waits = form && form.waits
    onMounted(() => waits && waits.add(adding.settled))
    onBeforeUnmount(() => waits && waits.delete(adding.settled))
    return { files, jobs: adding.jobs, again: adding.again, drop: adding.drop, choose, remove, dropping, drag: dropping.drag, add, addressOf, look, sizeText, t }
  },
}
</script>

<template>
  <div class="files" :class="{over: drag.over && !readonly}" @dragenter="dropping.enter" @dragover="dropping.enter" @dragleave="dropping.leave" @drop="dropping.let">
    <transition-group name="file">
      <div v-for="(file, at) in files" :key="file.id" class="file">
        <button class="file-look" type="button" :title="file.name" @click="look(files, at)"><FileThumb :file="file" /><span class="file-words"><span class="file-name">{{ file.name }}</span><span class="file-size">{{ sizeText(file.size) }}</span></span></button>
        <span class="file-tools"><a :href="addressOf(file, 'content')" :download="file.name" :title="t('Download')" :aria-label="t('Download {0}', file.name)">↓</a><button v-if="!readonly" type="button" :title="t('Remove')" :aria-label="t('Remove {0}', file.name)" @click="remove(file)">×</button></span>
      </div>
      <div v-for="job in jobs" :key="`job${job.key}`" class="file going" :class="{bad: job.problem, waiting: job.waiting}">
        <svg class="ring" viewBox="0 0 36 36" aria-hidden="true"><circle cx="18" cy="18" r="15" /><circle class="done" cx="18" cy="18" r="15" pathLength="100" :style="{strokeDashoffset: 100 - 100 * job.sent / Math.max(job.size, 1)}" /></svg>
        <span class="file-words"><span class="file-name">{{ job.name }}</span><span class="file-size" role="status">{{ job.problem || (job.waiting ? t('Waiting for the connection...') : t('{0} of {1}', sizeText(job.sent), sizeText(job.size))) }}</span></span>
        <span class="file-tools"><button v-if="job.problem" type="button" :title="t('Try again')" :aria-label="t('Try again')" @click="again(job)">↻</button><button type="button" :title="t('Stop')" :aria-label="t('Stop')" @click="drop(job)">×</button></span>
      </div>
    </transition-group>
    <label v-if="!readonly" class="file-add"><input type="file" class="sr" :multiple="several" @change="choose"><span aria-hidden="true">+</span>{{ hint || (several ? t('Add files, or drop them here') : files.length ? t('Replace') : t('Add a file, or drop it here')) }}</label>
    <span v-else-if="!files.length" class="f-read muted" />
  </div>
</template>
