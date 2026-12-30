// Links to places outside the website, made of what somebody types: a web address, an e-mail address, a telephone number.
import { t } from 'studio-kit'

import { isLink } from './runs.js'

// What is typed for the places outside, and the link it makes; empty while it is not one yet.
export const TYPED = {
  web: { label: t('Its web address'), example: 'example.com', from: 'https://', link: (text) => (/^https?:\/\//iu.test(text) ? text.replace(/^https?/iu, (scheme) => scheme.toLowerCase()) : `https://${text}`), whole: /[^/.]\.[^/.]/u },
  mail: { label: t('E-mail address'), example: 'hello@example.com', from: 'mailto:', link: (text) => `mailto:${text.replace(/^mailto:/iu, '')}`, whole: /^\S+@\S+\.\S+$/u },
  // "+49 (0)30 1234": the 0 in brackets is only for callers of the same country.
  call: { label: t('Telephone number'), example: '+1 555 0100', from: 'tel:', link: (text) => `tel:${text.replace(/^(\+[\d\s]*)\(0\)/u, '$1').replace(/[^\d+]/gu, '')}`, whole: /\d(\D*\d){2}/u },
}

// The link that what is typed for a place of this kind makes, empty while it is none.
export function linkOf(kind, text) {
  const said = text.trim()
  const { whole, link } = TYPED[kind]
  const made = whole.test(said) ? link(said) : ''
  return isLink(made) ? made : ''
}
export const mailLink = (text) => linkOf('mail', text)
export const phoneLink = (text) => linkOf('call', text)
