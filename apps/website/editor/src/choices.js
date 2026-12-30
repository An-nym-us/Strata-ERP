// Choices that sections and pieces share.
import { t } from 'studio-kit'

import { COLOURS } from './looks.js'

export const SEEN_ON = [['', t('Everywhere')], ['phone', t('Not on a phone')], ['desktop', t('Only on a phone')]]

// The colours of the look that something can take beside words, and how much there is of it, or of a movement.
export const TINTS = COLOURS.filter(([key]) => key !== 'ink')
export const STRENGTHS = [['little', t('Little')], ['usual', t('Usual')], ['much', t('Much')]]

// A picture fills its place, where some of it may be left out, or is shown whole.
export const FITS = [['fill', t('Fills its place')], ['whole', t('Shown whole')]]
export const SIZES = [['usual', t('Usual')], ['small', t('Small')], ['large', t('Large')]]
export const GAPS = [['usual', t('Usual')], ['none', t('None')], ['small', t('Small')], ['large', t('Large')]]

// Whether something leads to a page, which can open in a new tab: not to a part of this one, a mail or a call.
export const leadsToPage = ({ to }) => Boolean(to) && !/^(?:#|mailto:|tel:)/u.test(to)
