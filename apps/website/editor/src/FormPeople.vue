<script>
// Who is told when somebody writes with a form: colleagues who may read the messages, a few at the most. The server is asked who
// they are only when this is opened (form-people.js), and refuses to publish a form that tells somebody else.
import { computed, ref, watch } from 'vue'
import { PanelPart, PanelPick, StudioIcon, attempt, t, useSide } from 'studio-kit'

export default {
  name: 'FormPeople',
  components: { PanelPart, PanelPick, StudioIcon },
  props: { label: String, modelValue: { type: Array, default: () => [] } },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const MOST = 5 // the server takes no more (MostPeopleTold in Pieces.h)
    const site = useSide()
    const isOpen = ref(false)
    const inFooter = computed(() => Boolean(site.picked?.section) && site.inFooter(site.picked.section))
    watch(() => [isOpen.value, inFooter.value], ([open, footer]) => open && attempt(() => site.readPeople(footer)))

    const people = computed(() => site.peopleFor(inFooter.value))
    const called = (id) => site.personNamed(id, inFooter.value)
    const note = computed(() => props.modelValue.map(called).join(', ') || t('Nobody'))
    const others = computed(() => (people.value || []).filter(({ id }) => !props.modelValue.includes(id)))
    const choices = computed(() => [['', props.modelValue.length ? t('Somebody else') : t('Choose somebody')], ...others.value.map(({ id, name }) => [String(id), name])])
    const hasRoom = computed(() => props.modelValue.length < MOST && others.value.length > 0)
    const mayRead = (id) => !people.value || people.value.some((one) => one.id === id)
    // A form that tells nobody says nothing of it.
    const tell = (ids) => emit('update:modelValue', ids.length ? ids : null)
    const add = (id) => id && tell([...props.modelValue, Number(id)])
    const remove = (id) => tell(props.modelValue.filter((one) => one !== id))
    return { site, isOpen, people, called, note, choices, hasRoom, mayRead, add, remove, t }
  },
}
</script>

<template>
  <PanelPart :title="label" :note="note" :folded="!isOpen" @update:folded="isOpen = !$event">
    <div class="ws-records">
      <ul v-if="modelValue.length"><li v-for="id in modelValue" :key="id"><span>{{ called(id) }}</span><button type="button" :title="t('Remove')" :aria-label="t('Remove {0}', called(id))" @click="remove(id)"><StudioIcon name="x" :size="14" /></button></li></ul>
      <template v-for="id in modelValue" :key="id"><p v-if="!mayRead(id)" class="st-warning">{{ t('{0} can no longer read messages. Choose somebody else.', called(id)) }}</p></template>
      <PanelPick v-if="hasRoom" listed :label="t('Colleague')" :choices="choices" model-value="" @update:model-value="add" />
    </div>
    <p v-if="people && !people.length" class="st-hint">{{ t('Nobody may read messages yet. An administrator can give somebody the role "Website messages".') }}</p>
    <p class="st-hint">{{ site.kit.letters ? t('They get a bell and an e-mail when somebody writes, at most every 15 minutes.') : t('E-mail is not set up, so they get the bell alone.') }}</p>
  </PanelPart>
</template>
