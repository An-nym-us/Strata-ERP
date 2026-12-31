// Whom a page is for: everybody, people who log in, or people with certain roles, and what the editor says of it. Changing it is in
// opening-changes.js; who may do that, and who opens a page, is the server's to say (Opening.h).
import { t } from 'studio-kit'

export const [EVERYBODY, PEOPLE, ROLES] = ['everybody', 'people', 'roles']

export const isPrivate = (page) => [PEOPLE, ROLES].includes(page?.opens)
// What is said beside a private page wherever pages are listed; nothing of one for everybody.
export const saidOfLock = (page) => ({ [PEOPLE]: t('for people who log in'), [ROLES]: t('for certain roles') })[page?.opens] || ''
// Who sees a page that is published, and who begins to once it is.
export const whoSees = (page) => ({ [PEOPLE]: t('People who log in see it'), [ROLES]: t('People with certain roles see it') })[page.opens] || t('Everybody sees it')
export const saidOnceShown = (page) => ({ [PEOPLE]: t('Published. People who log in see it now.'), [ROLES]: t('Published. People with certain roles see it now.') })[page.opens] || t('Published. Everybody sees it now.')
export const saidOfShowing = (page) => ({ [PEOPLE]: t('The page is shown to people who log in'), [ROLES]: t('The page is shown to people with certain roles') })[page.opens] || t('The page is shown to everybody')

// What stands behind the address of a private page in a link: who follows it is asked to log in at once (ScriptOpening.h).
export const WITH_LOGIN = '?login'
