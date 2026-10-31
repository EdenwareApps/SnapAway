// Shared rules for "hide Explorer windows opened on hidden folders".
//
// DESIGN
// ------
// Explorer windows are not picked by process/title filters: the rule is about
// the FOLDER each tab has open. A window counts as "on a hidden folder" when any
// of its tabs points to a path that is itself hidden or that lives under a
// hidden ancestor (Windows FILE_ATTRIBUTE_HIDDEN, e.g. C:\Users\X\AppData\...).
//
// The decision is pure: the native shell enumeration and the attribute lookup
// are injected, so it can be tested without Win32.

// HWNDs are compared across sources (native enumeration, filters, persisted
// config) that may format them as "00000000001D06D8", "0x1d06d8" or "1D06D8".
function normalizeHwndKey(hwnd) {
  if (hwnd === null || hwnd === undefined) return ''
  let key = String(hwnd).trim().toUpperCase()
  if (key.startsWith('0X')) key = key.slice(2)
  key = key.replace(/^0+/, '')
  return key
}

function isExplorerProcessName(processName) {
  if (typeof processName !== 'string') return false
  const base = processName.toLowerCase().split(/[\\/]/).pop() || ''
  return base === 'explorer' || base === 'explorer.exe'
}

// folders: [{ hwnd, path }] (one entry per tab)
// isHiddenPath: (path) => boolean
// Returns a Set of normalized HWND keys that must be hidden together with the
// regular targets.
function collectHiddenExplorerWindowKeys(folders, isHiddenPath) {
  const keys = new Set()
  if (!Array.isArray(folders) || typeof isHiddenPath !== 'function') return keys

  const hiddenByPath = new Map()
  for (const entry of folders) {
    if (!entry || !entry.hwnd) continue
    const folderPath = typeof entry.path === 'string' ? entry.path : ''
    if (!folderPath) continue

    let hidden = hiddenByPath.get(folderPath)
    if (hidden === undefined) {
      try {
        hidden = isHiddenPath(folderPath) === true
      } catch {
        hidden = false
      }
      hiddenByPath.set(folderPath, hidden)
    }
    if (hidden) keys.add(normalizeHwndKey(entry.hwnd))
  }
  return keys
}

module.exports = {
  normalizeHwndKey,
  isExplorerProcessName,
  collectHiddenExplorerWindowKeys
}
