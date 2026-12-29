// Asking a route of an app itself, where there is no model's method for it.
import { t } from '@client/shared/texts.js'

export async function ask(path, body) {
  const answer = await fetch(path, body === undefined ? {} : { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) })
  const said = await answer.json().catch(() => null)
  if (!answer.ok) {
    throw new Error((said && said.error && said.error.message) || t('The server answered {0}', answer.status))
  }
  return said
}
