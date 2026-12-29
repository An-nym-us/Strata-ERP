// Rule (b) pure filter, SQL-side filter checks, and a source scan for fixed SQL and rule (a).
import assert from 'node:assert/strict'
import { readFileSync, readdirSync } from 'node:fs'
import { join } from 'node:path'
import test from 'node:test'
import { fileURLToPath } from 'node:url'

import * as sql from '../src/sql.mjs'
import { STATEMENT_START_PATTERN, keepStatementText } from '../src/pg-statements.mjs'

const sourceDirectory = fileURLToPath(new URL('../src/', import.meta.url))
const sourceNames = readdirSync(sourceDirectory).filter((name) => name.endsWith('.mjs')).sort()

// Every fixed SQL string exported by sql.mjs, including each schema statement.
function allSqlStatements() {
  const statements = new Set()
  for (const [name, value] of Object.entries(sql)) {
    if (typeof value === 'string' && name.startsWith('SQL_')) {
      statements.add(value)
    }
  }
  for (const statement of sql.SCHEMA_STATEMENTS) {
    statements.add(statement)
  }
  return [...statements]
}

test('rule b drops utility statements whole and never leaves hunter2 in the result', () => {
  const dropped = [
    "ALTER ROLE bob PASSWORD 'hunter2'",
    "CREATE USER bob WITH PASSWORD 'hunter2'",
    "  CREATE ROLE bob LOGIN PASSWORD 'hunter2'  ",
    'CREATE TABLE secret (value text)',
    'DROP TABLE important',
    'TRUNCATE important',
    "COPY (SELECT 'hunter2') TO PROGRAM 'echo hunter2'",
    'EXPLAIN SELECT 1',
    'SHOW password_encryption',
    'SET ROLE admin',
    "DO $$ BEGIN PERFORM 'hunter2'; END $$",
    "CALL dangerous('hunter2')",
    "-- comment then SELECT 'hunter2'",
  ]
  const result = dropped.map(keepStatementText)
  assert.deepEqual(result, dropped.map(() => null))
  assert.equal(JSON.stringify(result).includes('hunter2'), false)
})

test('rule b keeps only permitted prefixes, trims and cuts kept text to 300 characters', () => {
  const kept = [
    ['  SELECT 1  ', 'SELECT 1'],
    ['\tinsert into t values (1)', 'insert into t values (1)'],
    ['UpDaTe t SET a = 1', 'UpDaTe t SET a = 1'],
    ['DELETE FROM t WHERE a = 1', 'DELETE FROM t WHERE a = 1'],
    ['  WITH one AS (SELECT 1) SELECT * FROM one', 'WITH one AS (SELECT 1) SELECT * FROM one'],
  ]
  for (const [input, expected] of kept) {
    assert.equal(keepStatementText(input), expected)
  }
  const longAllowed = `SELECT ${'x'.repeat(400)}`
  const cut = keepStatementText(longAllowed)
  assert.equal(cut.length, 300)
  assert.equal(cut, longAllowed.slice(0, 300))
  const atBorder = `SELECT ${'x'.repeat(292)}\u{1F600}` // the last of 300 characters is one of two units
  assert.equal(keepStatementText(atBorder), atBorder)
  assert.equal(keepStatementText(`${atBorder}x`), atBorder)
  assert.equal(keepStatementText('\u017felect 1'), null)
  assert.equal(keepStatementText("ALTER ROLE bob PASSWORD 'hunter2'"), null)
  assert.equal(keepStatementText(null), null)
  assert.equal(keepStatementText(123), null)
  assert.equal(keepStatementText(''), null)
})

test('SQL filters pg_stat_statements before limiting and left-cuts to 300 through parameters', () => {
  assert.match(sql.SQL_TOP_STATEMENTS, /left\s*\(\s*btrim\s*\(\s*query\s*\)\s*,\s*\$2\s*\)/iu)
  assert.match(sql.SQL_TOP_STATEMENTS, /btrim\s*\(\s*query\s*\)\s*~\*\s*\$3/iu)
  assert.match(sql.SQL_TOP_STATEMENTS, /ORDER\s+BY\s+total_exec_time\s+DESC/iu)
  assert.match(sql.SQL_TOP_STATEMENTS, /LIMIT\s+\$1/iu)
  for (const keyword of ['SELECT', 'INSERT', 'UPDATE', 'DELETE', 'WITH']) {
    assert.ok(STATEMENT_START_PATTERN.includes(keyword))
  }
  assert.ok(STATEMENT_START_PATTERN.startsWith('^'))
})

test('source scan: only fixed SQL is sent, with no interpolation or plus joins', () => {
  const sqlSource = readFileSync(join(sourceDirectory, 'sql.mjs'), 'utf8')
  assert.equal(sqlSource.includes('${'), false)
  assert.equal(sqlSource.includes('+'), false)
  const statements = allSqlStatements()
  assert.ok(statements.length > 10)
  for (const statement of statements) {
    assert.equal(statement.includes('${'), false)
    assert.equal(statement.includes('+'), false)
  }
  for (const sourceName of sourceNames) {
    const text = readFileSync(join(sourceDirectory, sourceName), 'utf8')
    const withoutComments = text.replace(/\/\/[^\n]*/gu, '')
    for (const found of withoutComments.matchAll(/\.query\s*\(\s*([^,\n)]+)/gu)) {
      assert.match(found[1].trim(), /^[A-Za-z_$][\w$]*$/u, `${sourceName} must pass a fixed SQL constant or statement variable`)
    }
  }
})

test('source scan: pg_stat_activity never asks for the query column or star', () => {
  const activityStatements = allSqlStatements().filter((statement) => /pg_stat_activity/iu.test(statement))
  assert.equal(activityStatements.length, 1)
  const [activity] = activityStatements
  const selected = /SELECT([\s\S]*?)FROM\s+pg_stat_activity/iu.exec(activity)
  assert.ok(selected)
  assert.equal(selected[1].replace(/count\s*\(\s*\*\s*\)/giu, '').includes('*'), false)
  assert.doesNotMatch(selected[1], /\bquery\b/iu)
  assert.doesNotMatch(activity, /\bquery\b/iu)
  assert.match(activity, /query_start/iu)
  assert.match(activity, /xact_start/iu)
})
