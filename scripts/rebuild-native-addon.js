const { spawnSync } = require('node:child_process');
const path = require('node:path');
const { devDependencies } = require('../package.json');

const supported = new Set(['audio', 'icons', 'process', 'windows', 'iap', 'startup', 'minimal']);
const name = process.argv[2];
if (!supported.has(name)) throw new Error('Specify a known SnapAway addon');

const cwd = path.resolve(__dirname, '../src', name);
const result = spawnSync(process.execPath, [
    require.resolve('node-gyp/bin/node-gyp.js'),
    'rebuild',
    '--target=' + devDependencies.electron,
    '--dist-url=https://electronjs.org/headers',
    '--arch=x64'
], { cwd, stdio: 'inherit' });

if (result.error) throw result.error;
process.exitCode = result.status ?? 1;
