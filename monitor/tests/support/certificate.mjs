// A certificate of a test's own, made by openssl where it is on the PATH.
import { execFileSync } from 'node:child_process'
import { mkdtempSync, readFileSync, rmSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'

// Why a test that needs one is skipped.
export const NO_OPENSSL = 'openssl is not on the PATH to make a certificate'

// A certificate that signed itself, for the names and addresses in `subjects`, as { cert, key } in PEM; null without openssl.
export function makeCertificate(subjects = 'DNS:localhost') {
  const folder = mkdtempSync(join(tmpdir(), 'strata-monitor-tls-'))
  const [cert, key] = ['cert.pem', 'key.pem'].map((name) => join(folder, name))
  try {
    execFileSync('openssl', ['req', '-x509', '-newkey', 'ec', '-pkeyopt', 'ec_paramgen_curve:P-256', '-nodes', '-days', '1', '-keyout', key, '-out', cert, '-subj', '/CN=monitor-test', '-addext', `subjectAltName=${subjects}`], { stdio: 'ignore' })
    return { cert: readFileSync(cert), key: readFileSync(key) }
  } catch {
    return null
  } finally {
    rmSync(folder, { recursive: true, force: true })
  }
}
