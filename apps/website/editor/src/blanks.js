// Places to fill in: words in square brackets that stand on a new page where only its people know what to write. They are a closed
// list, so that "[1]" in somebody's text is none. Who puts one on a page takes it from here; page-check.js looks for them.
import { t } from 'studio-kit'

// Those only the pages for privacy, imprint and terms have (legal-pages.js).
export const LEGAL_BLANKS = [
  t('What is noted of a visit, and when it is deleted'),
  t('How long messages are kept'),
  t('Name of the authority'),
  t('Kind of company'),
  t('Court and number'),
  t('VAT number'),
  t('Country'),
  t('When an order is binding'),
  t('Which prices hold, and what is in them'),
  t('Ways to pay, and when'),
  t('Where you deliver or work, and how long it takes'),
  t('Whether something can be given back, for how long, and how'),
  t('What you do then'),
]

export const BLANKS = [
  // who and where
  t('Name of the person or company'),
  t('Street and number'),
  t('Postcode and town'),
  t('E-mail address'),
  t('Telephone number'),
  t('Date'),
  t('Name'),
  t('Name and address'),
  // on the pages every kind of website has
  t('Say in a sentence what you do and for whom'),
  t('Price'),
  t('When'),
  t('When and how it began'),
  t('Who works here'),
  t('how long'),
  // on those of one kind (trades.js)
  t('What you sell most'),
  t('What is new at the moment'),
  t('Product'),
  t('How long, and how'),
  t('Ways to pay'),
  t('What there is at noon'),
  t('What there is in the evening'),
  t('Dish'),
  t('What you offer'),
  t('How many people, and when'),
  t('What you build or put in'),
  t('Service'),
  t('Whether, and how much'),
  t('Places you go to'),
  t('How long it usually takes'),
  t('Place, or on the telephone'),
  t('How you keep things to yourself'),
  t('Treatment'),
  t('What to bring'),
  t('How long before to tell you'),
  t('Whether, and which'),
  t('When and where'),
  t('What there is through the year'),
  t('What you do for others'),
  t('How to become a member'),
  t('What happens'),
  t('What members pay'),
  t('From which age'),
  t('First thing'),
  t('Second thing'),
  t('Third thing'),
  ...LEGAL_BLANKS,
]

// The place to fill in with these words, as it stands on a page.
export const blank = (words) => `[${words}]`

// Those that still stand somewhere in a page, or in what every page shares.
export function blanksIn(content) {
  const written = JSON.stringify(content)
  return BLANKS.filter((words) => written.includes(JSON.stringify(blank(words)).slice(1, -1)))
}
