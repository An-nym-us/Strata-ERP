// The one place debug mode asks the server: a screen's technical facts, one record's kept data,
// asked by Settings. A 403 or 404 is a refusal (the answer is null: "Not available").

// One POST under /api/debug with a JSON body: the response and its JSON, or null when the server
// refuses this entry (403 or 404). No other request is tried after a refusal. A request that
// cannot be sent throws a sentence to show.
async function postDebug(path, body) {
  let response
  try {
    response = await fetch(`/api${path}`, { method: 'POST', headers: { Accept: 'application/json', 'Content-Type': 'application/json' }, body: JSON.stringify(body) })
  } catch {
    throw new Error('The server cannot be reached. Is "strata serve" running?')
  }
  if (response.status === 403 || response.status === 404) {
    return null
  }
  let data = null
  try {
    data = await response.json()
  } catch {
    // an answer without JSON: the status says what happened
  }
  return { response, data }
}

// What a failed answer says: the server's message, or the status when it gave none.
function failureText(data, response) {
  return (data && data.error && data.error.message) || `The server answered ${response.status}`
}

// One POST under /api/debug whose answer is read as JSON, or null when refused. Any other
// failure is thrown.
async function askDebugServer(path, body) {
  const got = await postDebug(path, body)
  if (got === null) {
    return null
  }
  if (!got.response.ok) {
    throw new Error(failureText(got.data, got.response))
  }
  return got.data
}

// The technical facts of one screen: its view (raw, combined and inherited), search view, action
// fields, access rights and record rules. `viewId` and `actionId` are left out when there are none.
export function debugScreen({ model, viewType, viewId, actionId } = {}) {
  const body = { model: model || '', view_type: viewType || '' }
  if (viewId) {
    body.view_id = Number(viewId)
  }
  if (actionId) {
    body.action_id = Number(actionId)
  }
  return askDebugServer('/debug/screen', body)
}

// One record's identity, who made and changed it, its external id and its values as kept.
export function debugRecord({ model, id } = {}) {
  return askDebugServer('/debug/record', { model: model || '', id: Number(id) })
}
