// What the panel asks about what stands above every page: the name, the button, the notice, and an entry of the menu with what it
// opens to. A field is described as those of pieces are (blocks.js).
import { t } from 'studio-kit'

import { FITS, SIZES } from './choices.js'

export const TITLE = { kind: 'text', key: 'title', label: t('Words') }
export const TO = { kind: 'link', key: 'to', label: t('Leads to'), none: t('Nowhere') }
export const HEADER = [
  { kind: 'text', key: 'name', label: t('Name of the website') },
  { kind: 'picture', key: 'art', label: t('Picture beside it'), none: true },
  { kind: 'pick', key: 'fit', label: t('How it is shown'), usual: 'fill', choices: [['fill', t('Fills a small box')], FITS[1]], leaves: true, when: (header) => Boolean(header.art) },
  { kind: 'pick', key: 'logo_size', label: t('How large it is'), usual: 'usual', choices: SIZES, leaves: true, when: (header) => Boolean(header.art) && header.fit === 'whole' },
  { kind: 'flag', key: 'logo_alone', label: t('Without the name beside it'), hint: t('The name is still read out.'), leaves: true, when: (header) => Boolean(header.art) },
  { kind: 'picture', key: 'tab', label: t('Sign in the browser’s tab'), none: true, onlyAdded: true, hint: t('A small square picture. Without one, the picture beside the name is taken.'), leaves: true },
  { kind: 'pick', key: 'arrangement', label: t('The menu stands'), usual: 'side', listed: true, choices: [['side', t('Beside the name')], ['middle', t('Below it')], ['bare', t('Behind a button')]] },
  { kind: 'flag', key: 'sticky', label: t('Stays in sight'), hint: t('While the page moves below it.') },
]
export const BUTTON = [{ kind: 'text', key: 'label', label: t('Words on the button'), placeholder: t('No button') }, TO]
export const NOTICE = [{ kind: 'text', key: 'title', label: t('What it says'), placeholder: t('No notice'), hint: t('Visitors can close it. It comes back when it says something else.') }, TO]
const BELOW = { kind: 'list', key: 'list', label: t('Opens to more'), most: 24, fresh: () => ({ title: t('One more'), to: '' }) }
export const NARROW = { ...BELOW, line: [TITLE, TO] }
export const WIDE = { ...BELOW, line: [TITLE, TO, { kind: 'text', key: 'text', label: t('A few words about it') }, { kind: 'picture', key: 'art', label: t('Picture'), none: true }] }
export const IS_WIDE = { kind: 'flag', key: 'wide', label: t('Opens wide'), hint: t('With pictures and a few words.') }
