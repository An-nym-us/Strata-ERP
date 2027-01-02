<script>
// The tab "Paper" beside a document: how everything a company prints looks. Nothing of it is a draft before something is changed here.
import { computed, onMounted, provide, reactive, ref } from 'vue'

import { t } from '@client/shared/texts.js'
import DocumentLook from '@client/documents/DocumentLook.vue'
import PanelNumber from '../kit/PanelNumber.vue'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import PanelText from '../kit/PanelText.vue'
import { useSide } from '../kit/own-side.js'
import { hasOtherSize, isHardToRead } from './companypaper.js'

export default {
  name: 'CompanyPaper',
  components: { DocumentLook, PanelNumber, PanelPart, PanelPick, PanelText },

  setup(_props, { expose }) {
    expose({})
    const { papers } = useSide()
    const problem = ref('')
    // Whatever is asked of the server here says by itself, in the tab, why it could not be done.
    const said = async (work) => {
      problem.value = ''
      await work().catch((failure) => {
        problem.value = failure.message
      })
    }
    onMounted(() => said(papers.open))
    const choose = (id) => said(() => papers.choose(Number(id)))
    const content = computed(() => (papers.isOpen ? papers.draft.content : null))
    provide('form', reactive({ values: computed(() => papers.shown) })) // what the pictures of the looks are drawn with
    const choicesOf = (name) => (papers.fields[name]?.selection || []).map(({ value, label }) => [value, label])
    const COLORS = [['primary', t('Main colour')], ['secondary', t('Second colour')]]
    const isHard = computed(() => COLORS.some(([member]) => /^#[\da-f]{6}$/iu.test(content.value[member]) && isHardToRead(content.value[member])))
    const isResized = computed(() => hasOtherSize(content.value, papers.draft.published.content))
    const companies = computed(() => papers.companies.map(({ id, name }) => [id, name]))
    return { papers, problem, choose, content, choicesOf, COLORS, isHard, isResized, companies, t }
  },
}
</script>

<template>
  <PanelPick v-if="companies.length > 1" :label="t('Company')" :model-value="papers.company.id" :choices="companies" listed @update:model-value="choose" />
  <p v-if="problem" class="st-warning">{{ problem }}</p>
  <template v-if="content">
    <p class="st-hint">{{ t('This is for every document of {0}.', papers.company.name) }}</p>
    <PanelPart :title="t('Look')">
      <DocumentLook v-if="papers.fields.report_look" :field="papers.fields.report_look" :model-value="content.look" @update:model-value="papers.set('look', $event)" />
      <label v-for="[member, called] in COLORS" :key="member" class="st-row"><span class="st-label">{{ called }}</span><span class="f-color"><input type="color" :value="content[member] || '#000000'" @input="papers.set(member, $event.target.value)"><span class="muted">{{ content[member] }}</span></span></label>
      <p v-if="isHard" class="st-hint">{{ t('This colour is hard to read on white paper.') }}</p>
      <PanelPick :label="t('Letters')" :model-value="content.font" :choices="choicesOf('font')" listed @update:model-value="papers.set('font', $event)" />
    </PanelPart>
    <PanelPart :title="t('Size')">
      <PanelPick :label="t('Paper')" :model-value="content.format" :choices="choicesOf('paper_format')" listed @update:model-value="papers.set('format', $event)" />
      <template v-if="content.format === 'custom'">
        <PanelNumber :label="t('Width in millimetres')" :model-value="content.width" :least="50" :most="1200" :step="0.1" @update:model-value="papers.set('width', $event)" />
        <PanelNumber :label="t('Height in millimetres')" :model-value="content.height" :least="50" :most="1200" :step="0.1" @update:model-value="papers.set('height', $event)" />
      </template>
      <p v-if="isResized" class="st-hint">{{ t('Labels printed on this paper get another size.') }}</p>
    </PanelPart>
    <PanelPart :title="t('Words')">
      <PanelText :label="t('Under the name')" long :most="200" :model-value="content.tagline" @update:model-value="papers.set('tagline', $event)" />
      <PanelText :label="t('At the foot of each page')" long :most="500" :model-value="content.footer" @update:model-value="papers.set('footer', $event)" />
      <p class="st-hint">{{ t('Two lines have room in each.') }}</p>
    </PanelPart>
    <p class="st-hint">{{ t('The picture, the name and the address stand in the company\'s settings.') }} <a :href="`/web#/a/res.company/${papers.company.id}`" target="_blank" rel="noopener noreferrer">{{ t('Open the company') }}</a></p>
  </template>
</template>
