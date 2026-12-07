const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawn } = require('node:child_process');
const { app, BrowserWindow } = require('electron');
const koffi = require('koffi');
const { splitElevatedWindowResult } = require('../src/main/elevated-window-result');

const parentData = path.join(os.tmpdir(), 'snapaway-recovery-parent-data');
const parentConfig = path.join(os.tmpdir(), 'snapaway-recovery-parent-config');
process.env.LOCALAPPDATA = parentData;
process.env.APPDATA = parentConfig;

const temp = fs.mkdtempSync(path.join(os.tmpdir(), 'snapaway-recovery-'));
process.env.LOCALAPPDATA = temp;
process.env.APPDATA = temp;
const recovery = require.resolve('../src/system/window-recovery');
const user32 = koffi.load('user32.dll');
const isVisible = user32.func('int __stdcall IsWindowVisible(uintptr_t)');
const hide = user32.func('int __stdcall ShowWindow(uintptr_t, int)');
const ownerOf = user32.func('uint32_t __stdcall GetWindowThreadProcessId(uintptr_t, _Out_ uint32_t *)');

function finish(code) {
    if (path.dirname(path.resolve(temp)) === path.resolve(os.tmpdir())) {
        fs.rmSync(temp, { recursive: true, force: true });
    }
    app.exit(code);
}

function runWorker(code, expectedExit) {
    return new Promise((resolve, reject) => {
        const child = spawn(process.execPath, ['-e', code], {
            env: { ...process.env, ELECTRON_RUN_AS_NODE: '1', LOCALAPPDATA: temp, APPDATA: temp },
            stdio: 'inherit',
            windowsHide: true
        });
        const timeout = setTimeout(() => child.kill(), 10000);
        child.once('error', reject);
        child.once('exit', exit => {
            clearTimeout(timeout);
            if (exit === expectedExit) resolve();
            else reject(new Error('Unexpected recovery worker exit: ' + exit));
        });
    });
}

function runHelper(action, hwnds, identities = []) {
    const executable = path.resolve(__dirname, '../src/helper/SnapAwayHelper.exe');
    const resultFile = path.join(temp, action + '.json');
    const payload = Buffer.from(JSON.stringify({ action, hwnds: hwnds.join(','), windows: JSON.stringify(identities), recoveryDirectory: path.join(temp, 'SnapAway', 'Data', 'window-recovery') })).toString('base64');
    return new Promise((resolve, reject) => {
        const child = spawn(executable, ['--payloadBase64', payload, '--resultFile', resultFile], { windowsHide: true });
        const timer = setTimeout(() => child.kill(), 10000);
        child.once('error', error => { clearTimeout(timer); reject(error); });
        child.once('exit', () => {
            clearTimeout(timer);
            try { resolve(JSON.parse(fs.readFileSync(resultFile, 'utf8'))); } catch (error) { reject(error); }
        });
    });
}

async function waitFor(predicate) {
    for (let i = 0; i < 100; i++) {
        if (predicate()) return;
        await new Promise(resolve => setTimeout(resolve, 50));
    }
    throw new Error('Expected window state was not reached');
}

app.whenReady().then(async () => {
    const managed = new BrowserWindow({ width: 250, height: 140, title: 'SnapAway recovery test' });
    const unrelated = new BrowserWindow({ width: 250, height: 140, title: 'Unrelated test window' });
    const handle = managed.getNativeWindowHandle().readBigUInt64LE();
    const otherHandle = unrelated.getNativeWindowHandle().readBigUInt64LE();
    const key = handle.toString(16).padStart(16, '0').toUpperCase();
    const otherKey = otherHandle.toString(16).padStart(16, '0').toUpperCase();
    const directory = path.join(temp, 'SnapAway', 'Data', 'window-recovery');
    await waitFor(() => isVisible(handle) && isVisible(otherHandle));
    process.env.LOCALAPPDATA = temp;
    hide(otherHandle, 0);
    await runWorker(`
        const assert = require('node:assert/strict');
        const user32 = require('koffi').load('user32.dll');
        const hide = user32.func('int __stdcall ShowWindowAsync(uintptr_t, int)');
        assert.equal(require(${JSON.stringify(recovery)}).remember('${key}'), 'recorded');
        assert.ok(hide(0x${key}n, 0));
        process.exit(71);
    `, 71);
    await waitFor(() => !isVisible(handle));
    fs.copyFileSync(path.join(directory, key + '.json'), path.join(directory, otherKey + '.json'));
    await runWorker(`if (require(${JSON.stringify(recovery)}).recover() !== 1) process.exit(72); setTimeout(() => {}, 1250);`, 0);
    assert.ok(isVisible(handle), 'recorded window was restored');
    assert.ok(!isVisible(otherHandle), 'a reused handle is not restored without the marker');
    assert.deepEqual(fs.readdirSync(directory), []);
    console.log('Window recovery after worker termination passed');

    const requested = [key, '0000000000000000'];
    const decimal = hwnd => BigInt('0x' + hwnd).toString(10);
    for (const [action, failure, expectedVisibility] of [
        ['hide-window', 'HIDE_FAILED', false],
        ['show-window', 'SHOW_FAILED', true]
    ]) {
        const pidOut = [0];
        const tid = ownerOf(handle, pidOut);
        const recoveryIdentity = [{ hwnd: decimal(key), pid: pidOut[0], tid, token: 918273 }];
        const result = await runHelper(action, requested.map(decimal), action === 'hide-window' ? recoveryIdentity : []);
        if (action === 'hide-window') {
            assert.equal(result.code, failure);
            assert.deepEqual(result.failed, [decimal(requested[1])], 'only the invalid HWND is reported as failed');
            assert.ok(fs.existsSync(path.join(directory, key + '.json')), 'successful hide persists its recovery journal');
            assert.equal(Boolean(isVisible(handle)), false, 'valid window is hidden even when another HWND in the batch fails');
            continue;
        }
        assert.equal(result.code, failure);
        assert.deepEqual(splitElevatedWindowResult(requested, result, failure, decimal),
            { succeeded: [key], failed: [requested[1]] });
        assert.equal(Boolean(isVisible(handle)), expectedVisibility);
    }
    for (const failedCall of [null, { success: false, error: 'HELPER_TIMEOUT' },
        { success: false, error: 'UAC_CANCELLED' }, { code: 'HIDE_FAILED', failed: ['999'] }]) {
        assert.deepEqual(splitElevatedWindowResult(requested, failedCall, 'HIDE_FAILED', decimal),
            { succeeded: [], failed: requested });
    }
    console.log('Native helper partial results and UAC failure handling passed');
    finish(0);
}).catch(error => {
    console.error(error);
    finish(1);
});
