// Starts the language server, that does all of the work. See compiler/src/cz/language_server.h.

const fs = require('fs');
const path = require('path');
const vscode = require('vscode');
const { LanguageClient } = require('vscode-languageclient/node');

const program = process.platform === 'win32' ? 'cz_language_server.exe' : 'cz_language_server';

let client;
let status;

/** The path from a setting, or undefined if it is empty */
function findSetting(name) {
    const value = vscode.workspace.getConfiguration('cz').get(name, '').trim();
    if (value === '' || path.isAbsolute(value)) { return value || undefined; }
    const folders = vscode.workspace.workspaceFolders ?? [];
    const paths = folders.map(folder => path.join(folder.uri.fsPath, value));
    return paths.find(file => fs.existsSync(file)) ?? paths[0] ?? value;
}

/** The newest one that is built, since it is the one that knows the most about the language */
async function findServer() {
    const setting = findSetting('server.path');
    if (setting) { return setting; }

    // null to also look in folders that are hidden, like build folders often are
    const files = await vscode.workspace.findFiles(`**/${program}`, null, 50);
    const found = files.map(file => file.fsPath).map(file => ({ file, time: fs.statSync(file).mtimeMs }));
    found.sort((a, b) => b.time - a.time);
    if (found.length > 0) { return found[0].file; }

    return (process.env.PATH ?? '').split(path.delimiter).filter(folder => folder !== '').map(folder => path.join(folder, program)).find(file => fs.existsSync(file));
}

/** A program that is running can't be replaced on windows, so without a copy it wouldn't be possible to build it while the editor is open. */
function copyServer(context, file) {
    if (process.platform !== 'win32') { return file; }
    const folder = context.globalStorageUri.fsPath;
    const copy = path.join(folder, `cz_language_server_${Math.round(fs.statSync(file).mtimeMs)}.exe`);
    fs.mkdirSync(folder, { recursive: true });
    if (fs.existsSync(copy) === false) {
        for (const old of fs.readdirSync(folder)) {
            // the ones that still are used by another window can't be removed
            if (old.startsWith('cz_language_server_')) { try { fs.unlinkSync(path.join(folder, old)); } catch { /* it is used */ } }
        }
        fs.copyFileSync(file, copy);
    }
    return copy;
}

async function start(context) {
    if (vscode.workspace.isTrusted === false) { return; }
    const server = await findServer();
    if (server === undefined || fs.existsSync(server) === false) {
        status.text = '$(warning) CZ';
        status.tooltip = server === undefined
            ? 'There is no cz_language_server in the workspace or PATH. Build it, or set cz.server.path.'
            : `There is no ${server}, see the setting cz.server.path.`;
        status.show();
        return;
    }

    const standardLibrary = findSetting('standardLibrary');
    const run = { command: copyServer(context, server), args: ['--stdio', ...(standardLibrary ? ['--std', standardLibrary] : [])] };
    client = new LanguageClient('cz', 'CZ', { run, debug: run }, {
        documentSelector: [{ scheme: 'file', language: 'cz' }],
        initializationOptions: { hasRenameCommand: true },
        synchronize: { fileEvents: vscode.workspace.createFileSystemWatcher('**/*.cz') }
    });
    status.text = '$(sync~spin) CZ';
    status.show();
    try {
        await client.start();
        status.text = 'CZ';
        status.tooltip = `${server}\nClick to restart, for example after building a new version`;
    } catch (error) {
        status.text = '$(error) CZ';
        status.tooltip = `The language server can't be started: ${error}`;
    }
}

async function stop() {
    const old = client;
    client = undefined;
    if (old) { try { await old.stop(); } catch { /* it has already stopped */ } }
}

async function restart(context) {
    await stop();
    await start(context);
}

/** Something new was made by a refactoring, let the user pick a better name */
async function renameAt(uri, position) {
    const editor = vscode.window.activeTextEditor;
    const file = vscode.Uri.parse(uri);
    if (editor === undefined || editor.document.uri.toString() !== file.toString()) { return; }
    const start = new vscode.Position(position.line, position.character);
    editor.selection = new vscode.Selection(start, start);
    await vscode.commands.executeCommand('editor.action.rename', [file, start]);
}

async function activate(context) {
    status = vscode.window.createStatusBarItem(vscode.StatusBarAlignment.Right);
    status.name = 'CZ';
    status.command = 'cz.restartServer';
    context.subscriptions.push(
        status,
        vscode.commands.registerCommand('cz.restartServer', () => restart(context)),
        vscode.commands.registerCommand('cz.renameAt', renameAt),
        vscode.workspace.onDidGrantWorkspaceTrust(() => restart(context)),
        vscode.workspace.onDidChangeConfiguration(change => {
            if (change.affectsConfiguration('cz.server.path') || change.affectsConfiguration('cz.standardLibrary')) { return restart(context); }
        })
    );
    await start(context);
}

module.exports = { activate, deactivate: stop };
