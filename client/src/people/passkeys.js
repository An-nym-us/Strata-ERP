// Passkeys, from the browser's side: the server's questions are put to the person's phone, computer or security key,
// and what it answers goes back. Bytes are written as base64 the way URLs take it.
import { api } from '../server/api.js'

export const toText = (bytes) => btoa(String.fromCharCode(...new Uint8Array(bytes))).replaceAll('+', '-').replaceAll('/', '_').replace(/[=]+$/u, '')
export const toBytes = (text) => Uint8Array.from(atob(text.replaceAll('-', '+').replaceAll('_', '/')), (letter) => letter.charCodeAt(0))

// Whether this browser can use one here: the page has to be encrypted (or on this computer), and reached by a name,
// as passkeys are made for names and never for a number.
export function passkeysWork(place = globalThis) {
  const name = place.location?.hostname || ''
  return Boolean(place.PublicKeyCredential && place.isSecureContext && !/^[\d.]+$|[:[]/u.test(name))
}

// What went wrong at the device in words of ours: the browser's own say little on purpose.
function explained(failure) {
  if (failure instanceof DOMException) {
    return Object.assign(new Error(failure.message), { code: failure.name === 'InvalidStateError' ? 'passkey_there' : 'passkey_stopped' })
  }
  return failure
}

// Logs in with a passkey: the device shows the ones it keeps for this server, so no login is typed.
export async function answerQuestion() {
  const { challenge, host } = await api.passkeyQuestion()
  let got
  try {
    got = await navigator.credentials.get({ publicKey: { challenge: toBytes(challenge), rpId: host, userVerification: 'required' } })
  } catch (failure) {
    throw explained(failure)
  }
  return { id: toText(got.rawId), client_data: toText(got.response.clientDataJSON), authenticator_data: toText(got.response.authenticatorData), signature: toText(got.response.signature) }
}

// The kinds the server takes: Ed25519, the P-256 curve, RSA.
const KINDS = [-8, -7, -257]

// Makes a passkey for `user` (as whoami tells them) and gives the passkeys they then have.
export async function makePasskey(user, password, name) {
  const offer = await api.beginPasskey(password)
  let made
  try {
    made = await navigator.credentials.create({
      publicKey: {
        challenge: toBytes(offer.challenge),
        rp: { id: offer.host, name: 'Strata' },
        user: { id: toBytes(offer.user), name: user.login, displayName: user.name },
        pubKeyCredParams: KINDS.map((alg) => ({ type: 'public-key', alg })),
        authenticatorSelection: { residentKey: 'required', requireResidentKey: true, userVerification: 'required' },
        excludeCredentials: offer.known.map((id) => ({ type: 'public-key', id: toBytes(id) })),
      },
    })
  } catch (failure) {
    throw explained(failure)
  }
  return api.keepPasskey({ name, client_data: toText(made.response.clientDataJSON), authenticator_data: toText(made.response.getAuthenticatorData()), public_key: toText(made.response.getPublicKey()) })
}
