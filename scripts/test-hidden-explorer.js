// Verifies the "hide Explorer windows open on hidden folders" rules WITHOUT
// touching Win32: the shell enumeration and the hidden-attribute lookup are
// injected fakes.
//
// Run: npm run test:hidden-explorer   (or: node scripts/test-hidden-explorer.js)
const assert = require('assert')
const {
  normalizeHwndKey,
  isExplorerProcessName,
  collectHiddenExplorerWindowKeys
} = require('../src/shared/hidden-explorer')

let passed = 0
function test(name, fn) {
  try {
    fn()
    passed += 1
    console.log(`  ok  ${name}`)
  } catch (error) {
    console.error(`  FAIL ${name}`)
    throw error
  }
}

const HIDDEN_FOLDER = 'C:\\Users\\Eden\\AppData\\Local\\Temp\\secret'
const HIDDEN_ANCESTOR = 'C:\\Users\\Eden\\AppData\\Local'
const NORMAL_FOLDER = 'J:\\Github\\Snapcover'

const isHiddenPath = (p) =>
  p === HIDDEN_FOLDER || p === HIDDEN_ANCESTOR || p.startsWith('C:\\Users\\Eden\\AppData\\')

test('normalizeHwndKey unifies the formats used across sources', () => {
  assert.strictEqual(normalizeHwndKey('00000000001D06D8'), '1D06D8')
  assert.strictEqual(normalizeHwndKey('0x1d06d8'), '1D06D8')
  assert.strictEqual(normalizeHwndKey('1D06D8'), '1D06D8')
  assert.strictEqual(normalizeHwndKey(null), '')
  assert.strictEqual(normalizeHwndKey(''), '')
})

test('isExplorerProcessName accepts the explorer process, and only it', () => {
  assert.ok(isExplorerProcessName('explorer.exe'))
  assert.ok(isExplorerProcessName('Explorer'))
  assert.ok(isExplorerProcessName('C:\\Windows\\explorer.exe'))
  assert.ok(!isExplorerProcessName('chrome.exe'))
  assert.ok(!isExplorerProcessName('explorerfoo.exe'))
  assert.ok(!isExplorerProcessName(''))
  assert.ok(!isExplorerProcessName(null))
})

test('no shell windows means nothing extra to hide', () => {
  assert.strictEqual(collectHiddenExplorerWindowKeys([], isHiddenPath).size, 0)
  assert.strictEqual(collectHiddenExplorerWindowKeys(null, isHiddenPath).size, 0)
  assert.strictEqual(collectHiddenExplorerWindowKeys(undefined, isHiddenPath).size, 0)
})

test('explicitly hidden folder is collected', () => {
  const keys = collectHiddenExplorerWindowKeys(
    [{ hwnd: '0000000000000AAA', path: HIDDEN_FOLDER }],
    isHiddenPath
  )
  assert.deepStrictEqual([...keys], ['AAA'])
})

test('folder under a hidden ancestor is collected', () => {
  const keys = collectHiddenExplorerWindowKeys(
    [{ hwnd: 'AAA', path: 'C:\\Users\\Eden\\AppData\\Local\\Temp\\deep\\deeper' }],
    isHiddenPath
  )
  assert.deepStrictEqual([...keys], ['AAA'])
})

test('visible folder is not collected', () => {
  const keys = collectHiddenExplorerWindowKeys(
    [{ hwnd: 'AAA', path: NORMAL_FOLDER }],
    isHiddenPath
  )
  assert.strictEqual(keys.size, 0)
})

test('one hidden tab is enough to hide the whole window', () => {
  const keys = collectHiddenExplorerWindowKeys(
    [
      { hwnd: 'AAA', path: NORMAL_FOLDER },
      { hwnd: '0000000000000AAA', path: HIDDEN_FOLDER }
    ],
    isHiddenPath
  )
  assert.deepStrictEqual([...keys], ['AAA'])
})

test('each window is decided independently', () => {
  const keys = collectHiddenExplorerWindowKeys(
    [
      { hwnd: 'AAA', path: NORMAL_FOLDER },
      { hwnd: 'BBB', path: HIDDEN_FOLDER },
      { hwnd: 'CCC', path: HIDDEN_ANCESTOR },
      { hwnd: 'DDD', path: NORMAL_FOLDER }
    ],
    isHiddenPath
  )
  assert.deepStrictEqual([...keys].sort(), ['BBB', 'CCC'])
})

test('entries without hwnd or path are ignored', () => {
  const keys = collectHiddenExplorerWindowKeys(
    [
      null,
      undefined,
      {},
      { hwnd: null, path: HIDDEN_FOLDER },
      { hwnd: 'AAA', path: '' },
      { hwnd: 'AAA', path: 42 }
    ],
    isHiddenPath
  )
  assert.strictEqual(keys.size, 0)
})

test('same folder is resolved only once per call', () => {
  let calls = 0
  collectHiddenExplorerWindowKeys(
    [
      { hwnd: 'AAA', path: HIDDEN_FOLDER },
      { hwnd: 'BBB', path: HIDDEN_FOLDER },
      { hwnd: 'CCC', path: HIDDEN_FOLDER }
    ],
    (p) => {
      calls += 1
      return isHiddenPath(p)
    }
  )
  assert.strictEqual(calls, 1)
})

test('a failing attribute lookup never breaks the hide', () => {
  const keys = collectHiddenExplorerWindowKeys(
    [{ hwnd: 'AAA', path: HIDDEN_FOLDER }],
    () => {
      throw new Error('access denied')
    }
  )
  assert.strictEqual(keys.size, 0)
})

test('non boolean truthy answers are not trusted', () => {
  const keys = collectHiddenExplorerWindowKeys(
    [{ hwnd: 'AAA', path: HIDDEN_FOLDER }],
    () => 'yes'
  )
  assert.strictEqual(keys.size, 0)
})

console.log(`\ntest-hidden-explorer: ${passed} passed`)
