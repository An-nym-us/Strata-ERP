// The question a button of a view asks before it does anything (confirm="...").
import { sure } from './store.js'
import { t } from './texts.js'

// Whether the person goes on with it: one that asks nothing just does.
export const isAgreed = async ({ confirm, string }) => !confirm || sure(confirm, string || t('Go on'))
