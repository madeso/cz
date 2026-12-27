// Runs the extension in a real editor, with the language server that is built last. Set CZ_TEST_VSCODE to the path of a installed
// editor to not download one.

const fs = require('fs');
const os = require('os');
const path = require('path');
const { runTests } = require('@vscode/test-electron');

const root = path.join(__dirname, '..');
const program = process.platform === 'win32' ? 'cz_language_server.exe' : 'cz_language_server';

function findServer() {
    const build = path.join(root, '../../build');
    const files = fs.existsSync(build) ? fs.readdirSync(build, { recursive: true }).filter(x => path.basename(x) === program).map(x => path.join(build, x)) : [];
    return files.sort((a, b) => fs.statSync(b).mtimeMs - fs.statSync(a).mtimeMs)[0];
}

async function main() {
    const server = process.env.CZ_TEST_SERVER ?? findServer();
    if (server === undefined) { throw new Error('Build cz_language_server first'); }
    const folder = fs.realpathSync.native(fs.mkdtempSync(path.join(os.tmpdir(), 'cz-test-')));
    const workspace = path.join(folder, 'workspace');
    fs.mkdirSync(path.join(workspace, '.vscode'), { recursive: true });
    fs.writeFileSync(path.join(workspace, '.vscode/settings.json'), JSON.stringify({ 'cz.server.path': server }));
    fs.writeFileSync(path.join(workspace, 'shapes.cz'), 'export struct Point { x: int; y: int; }\nexport func area(p: Point): int { return p.x * p.y; }\n');
    fs.writeFileSync(path.join(workspace, 'main.cz'), 'from shapes import Point;\n\nfunc main()\n{\n    let p = Point{x: 1, y: 2};\n    let size = area(p);\n}\n');
    try {
        await runTests({
            vscodeExecutablePath: process.env.CZ_TEST_VSCODE,
            extensionDevelopmentPath: root,
            extensionTestsPath: path.join(__dirname, 'extension.test.js'),
            launchArgs: [workspace, '--disable-extensions', '--disable-workspace-trust', '--user-data-dir', path.join(folder, 'user')]
        });
    } finally {
        try { fs.rmSync(folder, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 }); } catch { /* it is only temporary */ }
    }
}

main().catch(error => { console.error(error.message ?? error); process.exit(1); });
