const fs = require('node:fs');
const path = require('node:path');
const { randomInt, randomUUID } = require('node:crypto');
const koffi = require('koffi');
const config = require('../config/config.js');

const user32 = koffi.load('user32.dll');
const setProp = user32.func('int __stdcall SetPropW(uintptr_t, const char16_t *, uintptr_t)');
const getProp = user32.func('uintptr_t __stdcall GetPropW(uintptr_t, const char16_t *)');
const removeProp = user32.func('uintptr_t __stdcall RemovePropW(uintptr_t, const char16_t *)');
const ownerOf = user32.func('uint32_t __stdcall GetWindowThreadProcessId(uintptr_t, _Out_ uint32_t *)');
const visible = user32.func('int __stdcall IsWindowVisible(uintptr_t)');
const showAsync = user32.func('int __stdcall ShowWindowAsync(uintptr_t, int)');
const property = 'Edenware.SnapAway.HiddenWindow';
const directory = path.join(config.paths.data, 'window-recovery');
let pendingElevatedRecoveries = [];

function keyFor(hwnd) {
    if (typeof hwnd !== 'string' || !/^(?:0x)?[0-9a-f]{1,16}$/i.test(hwnd)) return null;
    const handle = BigInt(/^0x/i.test(hwnd) ? hwnd : '0x' + hwnd);
    return handle ? handle.toString(16).padStart(16, '0').toUpperCase() : null;
}

function owner(handle) {
    const pid = [0];
    return { tid: ownerOf(handle, pid), pid: pid[0] };
}

function sameWindow(handle, entry) {
    const { pid, tid } = owner(handle);
    return !!pid && pid === entry.pid && tid === entry.tid &&
        Number(getProp(handle, property)) === entry.token;
}

function recordPath(key) {
    return path.join(directory, key + '.json');
}

function hasRecord(hwnd) {
    const key = keyFor(hwnd);
    return !!key && fs.existsSync(recordPath(key));
}

function discard(file) {
    try { fs.unlinkSync(file); } catch (error) {
        if (error.code !== 'ENOENT') throw error;
    }
}

function remember(hwnd) {
    const key = keyFor(hwnd);
    if (!key) return 'unavailable';
    const handle = BigInt('0x' + key);
    const { pid, tid } = owner(handle);
    if (!pid || !tid || !visible(handle)) return 'unavailable';
    const token = randomInt(1, 0x7fffffff);
    const temp = path.join(directory, randomUUID() + '.tmp');
    try {
        fs.mkdirSync(directory, { recursive: true });
        const fd = fs.openSync(temp, 'wx');
        try {
            fs.writeFileSync(fd, JSON.stringify({ pid, tid, token }));
            fs.fsyncSync(fd);
        } finally {
            fs.closeSync(fd);
        }
        fs.renameSync(temp, recordPath(key));
        if (!setProp(handle, property, token)) {
            discard(recordPath(key));
            return 'access-denied';
        }
        return 'recorded';
    } catch (error) {
        console.warn('[WINDOW RECOVERY] Could not persist window ownership:', error.code);
        return 'unavailable';
    } finally {
        try { discard(temp); } catch (_) {}
    }
}

function prepareElevated(hwnd) {
    const key = keyFor(hwnd);
    if (!key) return null;
    const handle = BigInt('0x' + key);
    const { pid, tid } = owner(handle);
    if (!pid || !tid || !visible(handle)) return null;
    return { hwnd: BigInt('0x' + key).toString(10), pid, tid, token: randomInt(1, 0x7fffffff) };
}

function forgetIfVisible(hwnd) {
    const key = keyFor(hwnd);
    if (!key) return false;
    const handle = BigInt('0x' + key);
    const file = recordPath(key);
    try {
        const entry = JSON.parse(fs.readFileSync(file, 'utf8'));
        const matches = sameWindow(handle, entry);
        if (matches && !visible(handle)) return false;
        if (matches) removeProp(handle, property);
        discard(file);
        return true;
    } catch (error) {
        if (error.code !== 'ENOENT') console.warn('[WINDOW RECOVERY] Could not clear record:', error.code);
        return false;
    }
}

function recover() {
    pendingElevatedRecoveries = [];
    let files;
    try { files = fs.readdirSync(directory); } catch (error) {
        if (error.code !== 'ENOENT') console.warn('[WINDOW RECOVERY] Could not read journal:', error.code);
        return 0;
    }
    const handled = new Set();
    let restoreRequests = 0;
    for (const name of files) {
        if (/^[0-9a-f-]{36}\.tmp$/i.test(name)) {
            try { discard(path.join(directory, name)); } catch (_) {}
            continue;
        }
        if (!/^[0-9A-F]{16}\.json$/.test(name)) continue;
        const key = name.slice(0, 16);
        const handle = BigInt('0x' + key);
        try {
            const entry = JSON.parse(fs.readFileSync(recordPath(key), 'utf8'));
            if (!sameWindow(handle, entry) || visible(handle)) {
                forgetIfVisible(key);
                handled.add(key);
            } else if (showAsync(handle, 8)) {
                restoreRequests += 1;
                const timer = setTimeout(() => {
                    if (forgetIfVisible(key) && Array.isArray(config.hiddenWindows)) {
                        config.hiddenWindows = config.hiddenWindows.filter(hwnd => keyFor(hwnd) !== key);
                    } else if (sameWindow(handle, entry) && !visible(handle)) {
                        pendingElevatedRecoveries.push({
                            hwnd: BigInt('0x' + key).toString(10),
                            pid: entry.pid,
                            tid: entry.tid,
                            token: entry.token
                        });
                    }
                }, 1000);
                timer.unref();
            } else {
                // A lower-integrity SnapAway process cannot always show a window
                // owned by an elevated process. Keep the durable record and let
                // the main process retry through the elevated helper.
                pendingElevatedRecoveries.push({
                    hwnd: BigInt('0x' + key).toString(10),
                    pid: entry.pid,
                    tid: entry.tid,
                    token: entry.token
                });
            }
        } catch (error) {
            console.warn('[WINDOW RECOVERY] Could not recover record:', error.code);
        }
    }
    if (handled.size && Array.isArray(config.hiddenWindows)) {
        config.hiddenWindows = config.hiddenWindows.filter(hwnd => !handled.has(keyFor(hwnd)));
    }
    return restoreRequests;
}

function getPendingElevatedRecoveries() {
    return pendingElevatedRecoveries.map(item => ({ ...item }));
}

module.exports = { remember, prepareElevated, hasRecord, forgetIfVisible, recover, getPendingElevatedRecoveries };
