const fs = require('node:fs');
const path = require('node:path');

function armStartupRecovery(app) {
    const directory = app.getPath('userData');
    const file = path.join(directory, 'startup-recovery.json');
    const temporary = file + '.tmp';
    const version = app.getVersion();
    let previous;
    try {
        previous = JSON.parse(fs.readFileSync(file, 'utf8'));
    } catch (_) {}

    const attempts = previous?.version === version && Number.isSafeInteger(previous.attempts)
        ? Math.min(2, Math.max(0, previous.attempts))
        : 0;
    const forced = process.env.SNAPAWAY_SAFE_MODE;
    const safe = forced === '1' || (forced !== '0' && (attempts >= 2 ||
        (previous?.version === version && previous.safe === true)));
    if (safe) {
        process.env.SNAPAWAY_SAFE_MODE = '1';
        process.env.SNAPAWAY_DISABLE_GPU = '1';
    }

    function save(count) {
        try {
            fs.mkdirSync(directory, { recursive: true });
            fs.writeFileSync(temporary, JSON.stringify({ version, safe, attempts: count }));
            fs.renameSync(temporary, file);
        } catch (error) {
            console.warn('[STARTUP RECOVERY] Could not save state:', error.code);
        }
    }

    save(Math.min(attempts + 1, 2));
    const healthy = () => save(0);
    app.once('will-quit', healthy);
    app.once('session-end', healthy);
    app.whenReady().then(() => setTimeout(healthy, 60000).unref()).catch(() => {});
}

module.exports = { armStartupRecovery };
