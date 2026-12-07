'use strict';

const STATUS_DLL_INIT_FAILED_LOGOFF = 0xC000026B;
const DBG_TERMINATE_PROCESS = 0x40010004;
const ERROR_SHUTDOWN_IN_PROGRESS = 1115;

function normalizeExitCode(exitCode) {
    return Number.isInteger(exitCode) ? (exitCode >>> 0) : null;
}

function classifyProcessExit({ exitCode, reason, confirmed = false, querySeen = false, systemShutdown = false } = {}) {
    const code = normalizeExitCode(exitCode);
    const shutdownEvidence = confirmed || querySeen || systemShutdown;
    const shutdownCode = code === STATUS_DLL_INIT_FAILED_LOGOFF ||
        code === DBG_TERMINATE_PROCESS || code === ERROR_SHUTDOWN_IN_PROGRESS;
    if (shutdownEvidence && (shutdownCode || reason === 'killed' || reason === 'launch-failed' || reason === 'crashed' || reason === 'abnormal-exit' || reason === 'oom' || reason === undefined)) {
        return { classification: 'windows-session-end', exitCode: code, recoveryStatus: 'expected' };
    }
    return { classification: reason === 'clean-exit' ? 'expected-exit' : 'process-failure', exitCode: code,
        recoveryStatus: reason === 'killed' || reason === 'clean-exit' ? 'expected' : 'not-recovered' };
}

module.exports = {
    STATUS_DLL_INIT_FAILED_LOGOFF, DBG_TERMINATE_PROCESS, ERROR_SHUTDOWN_IN_PROGRESS,
    normalizeExitCode, classifyProcessExit
};
