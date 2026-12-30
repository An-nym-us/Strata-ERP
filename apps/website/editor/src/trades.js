// The kinds of website somebody can begin with, each with its words, its look and the page of its own (FirstWebsite.vue). They claim
// nothing of a business that its people did not say: no years, numbers, prices or customers' words. What only they know is a place to
// fill in (blanks.js). What is said for health and beauty promises no cure and no effect, on purpose: the law forbids it in many countries.
import { t } from 'studio-kit'

import { blank } from './blanks.js'

// Three cards beside each other under a title: [sign, title, words] of what there is, or [title, words] of each step.
const three = (title, cards) => ({ title, cards })
// Four lines that say `name` left and `value` right, to be filled in.
const list = (title, name, value = t('Price')) => ({ title, lines: Array.from({ length: 4 }, () => [blank(name), blank(value)]) })
const HOW_IT_GOES = t('How it goes')
const ONE_LINE = t('One line about it.')

export const TRADES = [
  {
    key: 'shop', label: t('A shop'), hint: t('Things people buy, in a place or by post'), look: 'harbour', art: 'counter', shows: t('Shelves and a counter in a shop'), page: t('Products'), go: t('Come and visit'),
    headline: t('Good things, chosen with care'), line: t('Come in, look around and take your time.'),
    offer: three(t('What you find here'), [['basket', blank(t('What you sell most')), t('Say in a sentence what makes it good.')], ['star', t('New in the shop'), blank(t('What is new at the moment'))], ['gift', t('Presents'), t('Something for every occasion, and wrapped if you like.')]]),
    steps: three(HOW_IT_GOES, [[t('Look around'), t('Here, or in the shop.')], [t('Ask us'), t('We help you find the right thing.')], [t('Take it home'), t('Or tell us where it should go.')]]),
    list: list(t('Some of what we have'), t('Product')),
    questions: [[t('Can I bring something back?'), blank(t('How long, and how'))], [t('Do you order things for me?'), t('Ask us. We see what is possible.')], [t('How can I pay?'), blank(t('Ways to pay'))]],
  },
  {
    key: 'food', label: t('A café or restaurant'), hint: t('Food and drink, tables and guests'), look: 'orchard', art: 'table', shows: t('A laid table with plates, bread and coffee'), page: t('Menu'), go: t('Book a table'),
    headline: t('Sit down, we are cooking'), line: t('Fresh food, and time to enjoy it.'),
    offer: three(t('From our kitchen'), [['sun', t('At noon'), blank(t('What there is at noon'))], ['cup', t('Coffee and cake'), t('For a short break or a long talk.')], ['flame', t('In the evening'), blank(t('What there is in the evening'))]]),
    steps: three(t('Your visit'), [[t('Book a table'), t('Call us or write.')], [t('Sit down'), t('We bring the card, and tell you what is good today.')], [t('Stay a while'), t('There is no hurry.')]]),
    list: list(t('Today and most days'), t('Dish')),
    questions: [[t('Do you have dishes without meat?'), blank(t('What you offer'))], [t('What about allergies?'), t('Tell us, and we say what is in each dish.')], [t('Can we celebrate at your place?'), blank(t('How many people, and when'))]],
  },
  {
    key: 'craft', label: t('Craft and repairs'), hint: t('Workshops, builders, gardeners, garages'), look: 'workshop', art: 'bench', shows: t('A workbench with tools on the wall behind it'), page: t('Services'), go: t('Ask for an offer'),
    headline: t('Done well, and explained first'), line: t('Tell us what is broken or missing. We look at it.'),
    offer: three(t('What we do'), [['wrench', t('Repairs'), t('We look first and say what it needs.')], ['gear', t('New work'), blank(t('What you build or put in'))], ['brush', t('Care'), t('So that it lasts.')]]),
    steps: three(HOW_IT_GOES, [[t('Tell us'), t('A few words or a photo are enough.')], [t('We look'), t('Then you hear what it costs.')], [t('We do it'), t('And clear up behind us.')]]),
    list: list(t('What it costs'), t('Service')),
    questions: [[t('Does an offer cost anything?'), blank(t('Whether, and how much'))], [t('Where do you work?'), blank(t('Places you go to'))], [t('How soon can you come?'), blank(t('How long it usually takes'))]],
  },
  {
    key: 'advice', label: t('Advice and services'), hint: t('Offices, consultants, agencies, teachers'), look: 'sky', art: 'desk', shows: t('A desk at a window with a lamp and a plant'), page: t('Services'), go: t('Arrange a talk'),
    headline: t('Clear answers to hard questions'), line: t('We listen first. Then we find a way together.'),
    offer: three(t('How we help'), [['speech', t('A first talk'), t('You tell us what it is about.')], ['chart', t('A plan'), t('What to do, in which order.')], ['hands', t('At your side'), t('Also when things change.')]]),
    steps: three(HOW_IT_GOES, [[t('Write to us'), t('In a few words.')], [t('We talk'), t('On the telephone or at a table.')], [t('You decide'), t('Whether and how it goes on.')]]),
    list: list(t('What we offer'), t('Service'), t('When')),
    questions: [[t('What does the first talk cost?'), blank(t('Whether, and how much'))], [t('Where do we meet?'), blank(t('Place, or on the telephone'))], [t('Who sees what I tell you?'), blank(t('How you keep things to yourself'))]],
  },
  {
    key: 'health', label: t('Health and beauty'), hint: t('Practices, salons, sports, wellness'), look: 'mint', art: 'garden', shows: t('Smooth stones, leaves and a bowl of water'), page: t('Treatments'), go: t('Make an appointment'),
    headline: t('Time for yourself'), line: t('Come and take a breath. We look after the rest.'),
    offer: three(t('What does you good'), [['heart', blank(t('Treatment')), t('Say in a sentence what happens.')], ['leaf', blank(t('Treatment')), t('Say in a sentence what happens.')], ['clock', t('Time enough'), t('We plan so that nobody has to hurry.')]]),
    steps: three(HOW_IT_GOES, [[t('Choose a day'), t('Call or write to us.')], [t('Come a little early'), t('So that you can settle in.')], [t('Tell us how you are'), t('Then we begin.')]]),
    list: list(t('Treatments'), t('Treatment')),
    questions: [[t('What should I bring?'), blank(t('What to bring'))], [t('What if I cannot come?'), blank(t('How long before to tell you'))], [t('Is it paid by my insurance?'), blank(t('Whether, and which'))]],
  },
  {
    key: 'club', label: t('A club or association'), hint: t('Sports, music, neighbours, good causes'), look: 'fernhill', art: 'gathering', shows: t('People at a long table under paper lanterns'), page: t('Dates'), go: t('Join us'),
    headline: t('Better together'), line: t('Come by and see whether you like it.'),
    offer: three(t('What we do'), [['people', t('We meet'), blank(t('When and where'))], ['calendar', t('We celebrate'), blank(t('What there is through the year'))], ['hands', t('We help'), blank(t('What you do for others'))]]),
    steps: three(HOW_IT_GOES, [[t('Come by'), t('Once, without promising anything.')], [t('Get to know us'), t('Ask whatever you like.')], [t('Join'), blank(t('How to become a member'))]]),
    list: list(t('The next dates'), t('What happens'), t('When')),
    questions: [[t('What does it cost?'), blank(t('What members pay'))], [t('Can children come?'), blank(t('From which age'))], [t('Can I help without being a member?'), t('Yes. Write to us.')]],
  },
  {
    key: 'other', label: t('Something else'), hint: t('Words that fit anything, to be typed over'), look: 'paper', art: 'fields', shows: t('Hills, trees and a path to a house'), page: t('What we do'), go: t('Write to us'),
    headline: t('Say what you do, in one line'), line: t('And one sentence about it.'),
    offer: three(t('What we do'), [['star', blank(t('First thing')), ONE_LINE], ['heart', blank(t('Second thing')), ONE_LINE], ['tick', blank(t('Third thing')), ONE_LINE]]),
    steps: three(HOW_IT_GOES, [[t('Write to us'), ONE_LINE], [t('We answer'), ONE_LINE], [t('We begin'), ONE_LINE]]),
    list: list(t('Some of what we have'), t('First thing')),
    questions: [[t('Do you order things for me?'), t('Ask us. We see what is possible.')], [t('How can I pay?'), blank(t('Ways to pay'))]],
  },
]
// The kind with this key; the last one, whose words fit anything, while nothing is chosen.
export const tradeOf = (key) => TRADES.find((trade) => trade.key === key) || TRADES.at(-1)
