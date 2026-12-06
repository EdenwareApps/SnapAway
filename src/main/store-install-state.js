/**
 * store-install-state.js
 * Distingue "reinstalação" de "atualização" em builds empacotadas (MSIX/APPX).
 *
 * O config.json do app fica em %LOCALAPPDATA%\SnapAway (fora do pacote), então
 * desinstalar pela Store NÃO apaga firstRun. Para saber se o pacote acabou de
 * ser instalado, gravamos um marcador em:
 *
 *   %LOCALAPPDATA%\Packages\<PackageFamilyName>\LocalState\install-marker.json
 *
 * Esse container é apagado pelo Windows quando o pacote é desinstalado e é
 * preservado nas atualizações enviadas pela Store. Logo:
 *   - marcador ausente  -> instalação nova (ou primeira execução desta versão)
 *   - marcador presente -> atualização / execução normal
 *
 * Segurança contra falso positivo na transição: instalações anteriores a esta
 * feature não têm marcador. Nesse caso só tratamos como reinstalação se o
 * LocalState for mais novo que o config.json — ou seja, o container foi
 * recriado depois da última execução do app. Se não der para afirmar, não
 * mexemos em nada.
 */

const fs = require('fs');
const path = require('path');

const MARKER_FILE_NAME = 'install-marker.json';

// C:\Program Files\WindowsApps\<Name>_<Version>_<Arch>__<PublisherId>\app\App.exe
const PACKAGE_PATH_PATTERN = /([^\\/]+)_(\d+(?:\.\d+){1,3})_([^_\\/]+)__([a-z0-9]+)[\\/]/i;

function parsePackageFullNameFromExecPath(execPath) {
    if (!execPath) {
        return null;
    }
    const match = PACKAGE_PATH_PATTERN.exec(execPath);
    if (!match) {
        return null;
    }
    const name = match[1];
    const publisherId = match[4].toLowerCase();
    return {
        // Package family name = nome + "_" + hash do publicador (sem versão/arch).
        packageFamilyName: `${name}_${publisherId}`,
        packageFullName: `${name}_${match[2]}_${match[3]}__${publisherId}`
    };
}

function getLocalStateDir(packageFamilyName, localAppData) {
    if (!packageFamilyName || !localAppData) {
        return null;
    }
    return path.join(localAppData, 'Packages', packageFamilyName, 'LocalState');
}

function readTimesMs(targetPath) {
    try {
        const stats = fs.statSync(targetPath);
        return {
            birthtimeMs: Number(stats.birthtimeMs) || 0,
            mtimeMs: Number(stats.mtimeMs) || 0
        };
    } catch (error) {
        return null;
    }
}

/**
 * Sincroniza o marcador de instalação do pacote.
 *
 * @param {object} options
 * @param {string} options.packageFamilyName  PFN do pacote em execução.
 * @param {string} options.localAppData       %LOCALAPPDATA% do usuário.
 * @param {string} options.version            Versão do app (informativa).
 * @param {string} [options.configPath]       Caminho do config.json gravado pelo app.
 * @param {number} [options.configModifiedAtMs] mtime do config.json no boot (antes de qualquer escrita).
 * @param {number} [options.now]              Injeção de tempo para testes.
 * @returns {{supported: boolean, freshInstall: boolean, ambiguous?: boolean, reason?: string}}
 */
function syncInstallMarker(options = {}) {
    const { packageFamilyName, localAppData, version, configPath, configModifiedAtMs, now = Date.now() } = options;
    const localStateDir = getLocalStateDir(packageFamilyName, localAppData);
    if (!localStateDir) {
        return { supported: false, freshInstall: false, reason: 'no-package-identity' };
    }

    const markerPath = path.join(localStateDir, MARKER_FILE_NAME);
    const hasMarker = fs.existsSync(markerPath);
    const newMarker = {
        version: version || null,
        packageFamilyName,
        markedAt: new Date(now).toISOString()
    };

    const writeMarker = () => {
        try {
            fs.mkdirSync(localStateDir, { recursive: true });
            fs.writeFileSync(markerPath, JSON.stringify(newMarker, null, 2));
            return true;
        } catch (error) {
            return false;
        }
    };

    if (hasMarker) {
        writeMarker();
        return { supported: true, freshInstall: false };
    }

    // Primeira execução desta feature: decide entre reinstalação e atualização.
    let freshInstall = false;
    let ambiguous = false;
    const localStateExists = fs.existsSync(localStateDir);
    // O main grava o config.json já no boot (idioma etc.), então o mtime precisa
    // ser capturado antes disso — por isso o caminho preferido é o snapshot.
    let configWrittenAt = typeof configModifiedAtMs === 'number' ? configModifiedAtMs : null;
    if (configWrittenAt === null && configPath && fs.existsSync(configPath)) {
        const configTimes = readTimesMs(configPath);
        if (configTimes) {
            configWrittenAt = configTimes.mtimeMs;
        }
    }
    const hasConfig = configWrittenAt !== null;

    if (!localStateExists) {
        // Container do pacote ainda não existe => o pacote acabou de ser instalado.
        // Se sobrou um config.json de uma instalação anterior, é reinstalação.
        freshInstall = hasConfig;
    } else if (hasConfig) {
        // Container já existia: só é reinstalação se ele foi criado depois da
        // última execução do app (instalações antigas, sem marcador).
        const localStateTimes = readTimesMs(localStateDir);
        if (!localStateTimes || !localStateTimes.birthtimeMs) {
            ambiguous = true;
        } else {
            freshInstall = localStateTimes.birthtimeMs > configWrittenAt;
        }
    }

    if (!writeMarker()) {
        return { supported: false, freshInstall: false, ambiguous, reason: 'marker-write-failed' };
    }

    return { supported: true, freshInstall, ambiguous };
}

module.exports = {
    MARKER_FILE_NAME,
    parsePackageFullNameFromExecPath,
    getLocalStateDir,
    syncInstallMarker
};
