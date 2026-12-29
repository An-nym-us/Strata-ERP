<script>
// What an app changes in the others, for who administers the database: the models of other apps it extends, with the
// fields it adds or changes and its methods that run before or after other apps' versions; the apps that extend its own
// models; and the screens of others it changes, each change with the element it is anchored on. A change found by its
// place, not by a name, may land elsewhere once another app adds something before it: it is marked.
import { titleOf } from './apps.js'
import { t } from '../shared/texts.js'
import DialogBox from '../shared/DialogBox.vue'

export default {
  name: 'AppChanges',
  components: { DialogBox },
  props: { app: { type: String, required: true }, changes: { type: Object, required: true } },
  emits: ['close'],

  setup(props, { expose }) {
    expose({})
    // The apps a method's versions belong to, the one that runs first first; this app's own stands out. An app with two versions
    // in a row (one of its own models and one it mixes in) is named once, with how many.
    const order = (apps) =>
      apps.reduce((out, name, at) => {
        const last = out[out.length - 1]
        if (last && last.name === name) {
          last.times += 1
        } else {
          out.push({ name, at, times: 1, own: name === props.app })
        }
        return out
      }, [])
    const loose = (screen) => screen.anchors.filter((anchor) => !anchor.named).length
    const nothing = () => !props.changes.models.length && !props.changes.changed_by.length && !props.changes.screens.length
    return { t, titleOf, order, loose, nothing }
  },
}
</script>

<template>
  <DialogBox :title="t('What {0} changes', titleOf(app))" wide @close="$emit('close')">
    <p v-if="nothing()" class="muted">{{ t('It changes no other app, and no app changes it.') }}</p>
    <section v-if="changes.models.length" class="changes-part">
      <h3>{{ t('Models of other apps it extends') }}</h3>
      <article v-for="(model, at) in changes.models" :key="model.model" class="change-card" :style="{'--i': at}">
        <header><b>{{ model.model }}</b><span class="muted">{{ t('made by {0}', titleOf(model.made_by)) }}</span></header>
        <p v-if="model.fields.length" class="change-fields">
          <span v-for="field in model.fields" :key="field.name" class="change-field" :class="{added: field.added}" :title="field.added ? t('Added by this app') : t('Changed by: {0}', field.apps.map(titleOf).join(', '))">{{ field.added ? '+' : '~' }} {{ field.name }}</span>
        </p>
        <div v-for="method in model.methods" :key="method.name" class="change-method">
          <code>{{ method.name }}</code>
          <ol class="change-order" :aria-label="t('Runs first')">
            <li v-for="one in order(method.apps)" :key="`${one.name} ${one.at}`" :class="{own: one.own}">{{ titleOf(one.name) }}<span v-if="one.times > 1" class="muted"> &times;{{ one.times }}</span></li>
          </ol>
        </div>
      </article>
    </section>
    <section v-if="changes.changed_by.length" class="changes-part">
      <h3>{{ t('Apps that extend its models') }}</h3>
      <article v-for="(model, at) in changes.changed_by" :key="`${model.app} ${model.model}`" class="change-card" :style="{'--i': at}">
        <header><b>{{ titleOf(model.app) }}</b><span class="muted">{{ model.model }}</span></header>
        <p v-if="model.fields.length" class="change-fields">
          <span v-for="field in model.fields" :key="field.name" class="change-field" :class="{added: field.added}">{{ field.added ? '+' : '~' }} {{ field.name }}</span>
        </p>
        <div v-for="method in model.methods" :key="method.name" class="change-method">
          <code>{{ method.name }}</code>
          <ol class="change-order"><li v-for="one in order(method.apps)" :key="`${one.name} ${one.at}`">{{ titleOf(one.name) }}</li></ol>
        </div>
      </article>
    </section>
    <section v-if="changes.screens.length" class="changes-part">
      <h3>{{ t('Screens of other apps it changes') }}</h3>
      <article v-for="(screen, at) in changes.screens" :key="screen.view" class="change-card" :class="{loose: loose(screen)}" :style="{'--i': at}">
        <header><b>{{ screen.changes }}</b><span class="muted">{{ screen.model }}</span></header>
        <ul class="change-anchors">
          <li v-for="(anchor, place) in screen.anchors" :key="place" :class="{loose: !anchor.named}" :title="anchor.named ? t('Found by its name: it stays put when the screen changes.') : t('Found by its place or its kind: another app adding something first may move it.')">
            <span class="change-where">{{ anchor.position }}</span><code>{{ anchor.at }}</code>
          </li>
        </ul>
      </article>
    </section>
    <template #foot><span class="grow" /><button class="btn quiet" type="button" @click="$emit('close')">{{ t('Close') }}</button></template>
  </DialogBox>
</template>
