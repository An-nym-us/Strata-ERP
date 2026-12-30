// monitor.conf parsing: defaults, options, watch passwords, and rejection of malformed or unsafe settings.
import assert from 'node:assert/strict'
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import test from 'node:test'

import { parseMonitorConfiguration, readMonitorConfiguration } from '../src/config.mjs'

// Reads one in-memory configuration from a temporary file so range checks run through the normal loader.
function configurationFromText(text) {
  const folder = mkdtempSync(join(tmpdir(), 'strata-monitor-config-'))
  try {
    const path = join(folder, 'monitor.conf')
    writeFileSync(path, text, 'utf8')
    return readMonitorConfiguration(path)
  } finally {
    rmSync(folder, { recursive: true, force: true, maxRetries: 5, retryDelay: 100 })
  }
}

test('configuration reads options and resolves each watch password_file beside monitor.conf', () => {
  const folder = mkdtempSync(join(tmpdir(), 'strata-monitor-config-'))
  try {
    writeFileSync(join(folder, 'watch-login.txt'), '  pass with spaces  \r\n', 'utf8')
    const configPath = join(folder, 'monitor.conf')
    writeFileSync(
      configPath,
      [
        '[options]',
        '# a comment',
        'http_interface = 127.0.0.1',
        'http_port = 9001',
        'silent_after = 45',
        'keep_days = 7',
        'collect_seconds = 9',
        'database_size_seconds = 120',
        'db_host = history.internal',
        'db_port = 5544',
        'db_name = history',
        'db_user = hub',
        'db_password = secret value',
        'db_ca_file = authorities/history.pem',
        '',
        '[watch:erp-db]',
        'host = pg.internal',
        'port = 5433',
        'database = erp',
        'user = monitor_login',
        'password_file = watch-login.txt',
        'ca_file = authorities/erp.pem',
      ].join('\n'),
      'utf8',
    )
    const config = readMonitorConfiguration(configPath)
    assert.equal(config.httpInterface, '127.0.0.1')
    assert.equal(config.httpPort, 9001)
    assert.equal(config.silentAfterSeconds, 45)
    assert.equal(config.keepDays, 7)
    assert.equal(config.collectSeconds, 9)
    assert.equal(config.databaseSizeSeconds, 120)
    assert.equal(config.dbHost, 'history.internal')
    assert.equal(config.dbPort, 5544)
    assert.equal(config.dbName, 'history')
    assert.equal(config.dbUser, 'hub')
    assert.equal(config.dbPassword, 'secret value')
    assert.equal(config.dbCaFile, join(folder, 'authorities', 'history.pem')) // beside monitor.conf, read only when used
    assert.deepEqual(config.watches, [
      { name: 'erp-db', host: 'pg.internal', port: 5433, database: 'erp', user: 'monitor_login', password: '  pass with spaces  ', caFile: join(folder, 'authorities', 'erp.pem') },
    ])
  } finally {
    rmSync(folder, { recursive: true, force: true, maxRetries: 5, retryDelay: 100 })
  }
})

test('configuration rejects unknown sections and settings, duplicates, bad ranges and missing passwords', () => {
  assert.throws(() => parseMonitorConfiguration('http_port = 8790\n'), /\[options\] is missing/u)
  assert.throws(() => parseMonitorConfiguration('[other]\nfoo = bar\n'), /unknown section/u)
  assert.throws(() => parseMonitorConfiguration('[options]\nunknown_key = 1\n'), /does not know/u)
  assert.throws(() => parseMonitorConfiguration('[options]\nhttp_port = 1\nhttp_port = 2\n'), /more than once/u)
  assert.throws(() => configurationFromText('[options]\nhttp_port = 0\n'), /http_port must be between/u)
  assert.throws(() => configurationFromText('[options]\nsilent_after = 0\n'), /silent_after must be between 1/u)
  assert.throws(() => configurationFromText('[options]\nkeep_days = nope\n'), /keep_days must be a whole number/u)
  assert.throws(() => configurationFromText('[options]\nkeep_days = 0\n'), /keep_days must be between 1/u)
  assert.throws(() => configurationFromText('[options]\ncollect_seconds = 0\n'), /collect_seconds must be between 1 and 86400/u)
  assert.throws(() => configurationFromText('[options]\ncollect_seconds = 86401\n'), /collect_seconds must be between 1 and 86400/u)
  assert.throws(() => configurationFromText('[options]\ncollect_seconds = nope\n'), /collect_seconds must be a whole number/u)
  assert.throws(() => configurationFromText('[options]\ndatabase_size_seconds = 0\n'), /database_size_seconds must be between 1 and 86400/u)
  assert.throws(() => configurationFromText('[options]\ndatabase_size_seconds = 86401\n'), /database_size_seconds must be between 1 and 86400/u)
  assert.throws(() => configurationFromText('[options]\ndatabase_size_seconds = nope\n'), /database_size_seconds must be a whole number/u)
  assert.throws(() => parseMonitorConfiguration('[options]\n\n[watch:bad name]\nuser = monitor\npassword_file = x\n'), /watch name/u)
  for (const dotName of ['.', '..']) {
    assert.throws(() => parseMonitorConfiguration(`[options]\n\n[watch:${dotName}]\nuser = monitor\npassword_file = x\n`), /watch name/u)
    assert.throws(() => parseMonitorConfiguration(`[options]\n\n[server:${dotName}]\nkey_file = x\n`), /server name/u)
  }
  assert.throws(() => configurationFromText('[options]\n\n[watch:erp]\nuser = monitor\n'), /password_file is required/u)
})

test('configuration template parses into the documented option and watch shape', () => {
  const template = readFileSync(new URL('../monitor.conf.example', import.meta.url), 'utf8')
  const parsed = parseMonitorConfiguration(template)
  assert.equal(parsed.watches.size, 1)
  assert.equal(parsed.options.get('http_interface').value, '127.0.0.1')
  assert.equal(parsed.options.get('db_name').value, 'strata_monitor')
  assert.equal(parsed.options.get('collect_seconds').value, '5')
  assert.equal(parsed.options.get('database_size_seconds').value, '60')
  assert.equal(parsed.options.get('silent_after').value, '5')
  assert.equal(parsed.options.get('keep_days').value, '90')
  assert.equal(parsed.watches.get('erp-db').get('user').value.length > 0, true)
})

test('configuration defaults listen locally, collect every 5 seconds and keep 90 days of minute rollups', () => {
  const config = configurationFromText('[options]\n')
  assert.equal(config.httpInterface, '127.0.0.1')
  assert.equal(config.httpPort, 8790)
  assert.equal(config.collectSeconds, 5)
  assert.equal(config.databaseSizeSeconds, 60)
  assert.equal(config.silentAfterSeconds, 5)
  assert.equal(config.keepDays, 90)
})

test('configuration enforces the report key length bounds at load time', () => {
  const folder = mkdtempSync(join(tmpdir(), 'strata-monitor-config-'))
  try {
    const keyPath = join(folder, 'key.txt')
    const configPath = join(folder, 'monitor.conf')
    writeFileSync(configPath, '[options]\n\n[server:erp-1]\nkey_file = key.txt\n', 'utf8')
    writeFileSync(keyPath, 'k'.repeat(512), 'utf8')
    assert.equal(readMonitorConfiguration(configPath).reportKeys.get('erp-1').length, 512)
    for (const bad of ['k'.repeat(31), 'k'.repeat(513), `${'k'.repeat(32)} with space`, `${'k'.repeat(32)}\x01`]) {
      writeFileSync(keyPath, bad, 'utf8')
      assert.throws(
        () => readMonitorConfiguration(configPath),
        /key_file must hold 32 to 512 letters, digits or signs, no spaces/u,
      )
    }
  } finally {
    rmSync(folder, { recursive: true, force: true, maxRetries: 5, retryDelay: 100 })
  }
})
