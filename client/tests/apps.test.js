// Unit tests of what the Apps screen works out: which apps come along, and what they are called.
import assert from 'node:assert/strict'
import { test } from 'node:test'

const { broughtAlong, inUse, leftName, namesApp, titleOf } = await import('../src/settings/apps.js')

test('installing an app brings what it needs and is not there yet, followed through', () => {
  const apps = [
    { name: 'base', state: 'installed' },
    { name: 'contacts', state: 'uninstalled', depends: ['base'] },
    { name: 'mail', state: 'uninstalled', depends: ['contacts'] },
    { name: 'off', state: 'off', depends: [] },
    { name: 'sale', state: 'uninstalled', depends: ['mail', 'contacts', 'off', 'lost', 'broken'] },
    { name: 'broken', state: 'refused', depends: [] },
  ]
  assert.deepEqual(broughtAlong(apps[4], apps), ['mail', 'contacts'])
  assert.deepEqual(broughtAlong(apps[0], apps), [])
  assert.deepEqual(apps.map(inUse), [true, false, false, true, false, false])
  assert.equal(titleOf('project_demo_more'), 'Project demo more')
})

test('apps: an app is uninstalled only when its own name was typed', () => {
  assert.ok(namesApp('equipment', 'equipment') && namesApp(' Equipment ', 'equipment'))
  assert.ok(!namesApp('', 'equipment') && !namesApp('equip', 'equipment') && !namesApp('sale', 'equipment'))
})

test('apps: what is left of a field is deleted by the name of the field, of a model by the name of the model', () => {
  assert.equal(leftName({ model: 'sale.order', field: 'colour' }), 'colour')
  assert.equal(leftName({ model: 'sale.order', field: '' }), 'sale.order')
})
