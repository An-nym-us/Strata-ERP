// What a watched PostgreSQL on another computer has to show before the hub tells it anything: encryption, and a certificate of
// an authority the hub trusts that names the address asked. The servers here are pretended ones that ask for the password.
import assert from 'node:assert/strict'
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { createServer } from 'node:net'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import test from 'node:test'
import { TLSSocket, createSecureContext } from 'node:tls'
import pg from 'pg'

import { encryptionFor } from '../src/database.mjs'
import { NO_OPENSSL, makeCertificate } from './support/certificate.mjs'

const PASSWORD = 'the watch password of this test'
const SSL_REQUEST = Buffer.from([0, 0, 0, 8, 4, 210, 22, 47])
const ASKS_FOR_PASSWORD = Buffer.from([82, 0, 0, 0, 8, 0, 0, 0, 3]) // AuthenticationCleartextPassword

// Asks a pretended PostgreSQL that has the certificate `tls`, or none, as the hub would one on another computer whose
// authorities are `caFile`. Gives why the connection failed and all that the server was told after the request for TLS; it
// hangs up once it was told the password.
async function connectAsWatch({ tls, caFile }) {
  let told = ''
  let first = null
  const server = createServer((socket) => {
    socket.on('error', () => {})
    const listen = (stream) => stream.on('data', (part) => {
      told += part.toString('latin1')
      if (told.includes(PASSWORD)) {
        socket.destroy()
      } else {
        stream.write(ASKS_FOR_PASSWORD)
      }
    })
    socket.once('data', (request) => {
      first = request
      if (!tls) {
        listen(socket)
        socket.write('N')
        return
      }
      socket.write('S')
      const secure = new TLSSocket(socket, { isServer: true, secureContext: createSecureContext(tls) })
      secure.on('error', () => {})
      listen(secure)
    })
  })
  await new Promise((done) => {
    server.listen(0, '127.0.0.1', done)
  })
  // The settings are those of another computer; only the address is this one, where the pretended server is.
  const client = new pg.Client({ host: '127.0.0.1', port: server.address().port, user: 'monitor', database: 'postgres', password: PASSWORD, ssl: encryptionFor('10.0.0.5', caFile) })
  client.on('error', () => {})
  const over = new Promise((done) => {
    server.once('connection', (socket) => socket.once('close', done))
  })
  const error = await client.connect().then(() => null, (failure) => failure)
  await over // nothing more can come
  await new Promise((done) => {
    server.close(done)
  })
  return { error, told, first }
}

test('a watched PostgreSQL that does not encrypt is told nothing', async () => {
  const { error, told, first } = await connectAsWatch({ tls: null })
  assert.deepEqual(first, SSL_REQUEST)
  assert.match(error.message, /does not support SSL/u)
  assert.equal(told, '')
})

test('a watched PostgreSQL gets the password only with a trusted certificate for its own address', async (context) => {
  const [right, stranger, elsewhere] = [makeCertificate('IP:127.0.0.1'), makeCertificate('IP:127.0.0.1'), makeCertificate('DNS:localhost,IP:10.0.0.6')]
  if (!right) {
    context.skip(NO_OPENSSL)
    return
  }
  const folder = mkdtempSync(join(tmpdir(), 'monitor-ca-'))
  context.after(() => rmSync(folder, { recursive: true, force: true }))
  const caFile = join(folder, 'ca.pem')
  writeFileSync(caFile, Buffer.concat([right.cert, elsewhere.cert]))
  const trusted = await connectAsWatch({ tls: right, caFile })
  assert.ok(trusted.told.includes(PASSWORD)) // the pretended server does ask, and is told when all is right
  const refusals = [
    [{ tls: right }, /self-signed/u], // the system's authorities do not know it
    [{ tls: stranger, caFile }, /self-signed/u],
    [{ tls: elsewhere, caFile }, /does not match certificate's altnames/u], // also not when it says localhost
  ]
  await Promise.all(refusals.map(async ([server, reason]) => {
    const { error, told } = await connectAsWatch(server)
    assert.match(error.message, reason)
    assert.equal(told, '')
  }))
})
