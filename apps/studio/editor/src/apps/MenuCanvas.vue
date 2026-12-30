<script>
// The app as people find it: its picture on the home screen, and its menu with everything that drops down laid open. Entries of
// Studio's are picked with a click and dragged beside others or under one that holds some; those of the app stand fast.
import { ref } from 'vue'
import { t } from '@client/shared/texts.js'

import StudioIcon from '../kit/StudioIcon.vue'
import { takeUp } from '../kit/dragging.js'
import { useSide } from '../kit/own-side.js'
import AppPicture from './AppPicture.vue'
import EntryWork from './EntryWork.vue'
import MenuLine from './MenuLine.vue'
import { siteUnder } from './menu.js'

export default {
  name: 'MenuCanvas',
  components: { AppPicture, EntryWork, MenuLine, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const app = useSide()
    const nav = ref(null)
    const landing = ref(null) // while dragging: where the entry would stand, { under, after }
    const boxesIn = (holder) => [...holder.children].filter((one) => one.dataset.line).map((one) => ({ key: one.dataset.line, box: one.getBoundingClientRect() }))
    // What holds others stands in the bar alone.
    const boxesFor = (line) => ({
      bar: boxesIn(nav.value),
      lists: line.holds ? [] : [...nav.value.querySelectorAll('[data-list]')].map((list) => ({ key: list.dataset.list, box: list.getBoundingClientRect(), lines: boxesIn(list) })),
    })
    const isLeftwards = () => getComputedStyle(nav.value).direction === 'rtl'
    const take = (event, line) => {
      if (!line.entry || app.looking) {
        return
      }
      takeUp(event, {
        name: app.called(line),
        scroll: nav.value.closest('.st-canvas'),
        move: (now) => (landing.value = siteUnder({ x: now.clientX, y: now.clientY }, boxesFor(line), isLeftwards())),
        drop: () => {
          app.pick(line.key)
          app.move(line.key, landing.value)
        },
        end: () => (landing.value = null),
      })
    }
    const isLanding = (under, after) => landing.value?.under === under && landing.value.after === after
    const add = ({ label, opens }) => {
      const { site } = app.adding
      app.adding = null
      app.add(label, opens, site)
    }
    const lastOf = (lines) => lines.at(-1)?.key || ''
    return { app, nav, take, isLanding, add, lastOf, t }
  },
}
</script>

<template>
  <div class="st-app" :class="{looking: app.looking}" @click.self="app.pick('')">
    <div class="st-app-home"><AppPicture :key="app.icon" :icon="app.icon" :name="app.name" /><b>{{ app.name }}</b><small>{{ t('On the home screen') }}</small></div>
    <nav class="st-app-menu" :aria-label="t('Menu')" @click.self="app.pick('')">
      <b class="st-app-name">{{ app.name }}</b>
      <ul ref="nav" class="st-app-bar" :class="{'lands-first': isLanding('', '')}">
        <li v-for="line in app.bar" :key="line.key" :data-line="line.key" :class="{lands: isLanding('', line.key)}">
          <MenuLine :line="line" @pointerdown="take($event, line)" />
          <ul v-if="line.holds || line.children.length" class="st-app-drop" :data-list="line.holds ? line.key : null" :class="{'lands-first': isLanding(line.key, '')}">
            <li v-for="child in line.children" :key="child.key" :data-line="child.key" :class="{lands: isLanding(line.key, child.key)}"><MenuLine :line="child" @pointerdown="take($event, child)" /></li>
            <li v-if="line.holds && !app.looking"><button type="button" class="st-app-add" @click="app.askNew({under: line.key, after: lastOf(line.children)})"><StudioIcon name="plus" :size="14" />{{ t('Add') }}</button></li>
          </ul>
        </li>
        <li v-if="!app.looking"><button type="button" class="st-app-add" @click="app.askNew({under: '', after: lastOf(app.bar)})"><StudioIcon name="plus" :size="14" />{{ t('Add') }}</button></li>
      </ul>
    </nav>
    <p v-if="!app.bar.length" class="st-hint">{{ t('Nothing is in it yet. An app with nothing in it is not shown to anybody.') }}</p>
    <EntryWork v-if="app.adding" :in-group="Boolean(app.adding.site?.under)" @close="app.adding = null" @done="add" />
  </div>
</template>
