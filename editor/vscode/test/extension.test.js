// Runs inside of the editor, see run.js

const assert = require('assert');
const path = require('path');
const vscode = require('vscode');

const run = (command, ...parameters) => vscode.commands.executeCommand(command, ...parameters);

async function waitFor(what, find) {
    for (let index = 0; index < 100; index += 1) {
        const found = await find();
        if (found) { return found; }
        await new Promise(resolve => setTimeout(resolve, 100));
    }
    throw new Error(`There never was ${what}`);
}

const steps = {
    async 'shows errors'({ document }) {
        const errors = await waitFor('a error', () => { const x = vscode.languages.getDiagnostics(document.uri); return x.length > 0 && x; });
        assert.strictEqual(errors[0].message, "There is no function named 'area'");
        assert.strictEqual(errors[0].source, 'cz');
    },
    async 'has a fix for the error'({ document, find }) {
        const actions = await run('vscode.executeCodeActionProvider', document.uri, new vscode.Range(find('area(p)'), find('area(p)')));
        const action = actions.find(x => x.title === "Import 'area' from shapes");
        assert(action, actions.map(x => x.title).join());
        await vscode.workspace.applyEdit(action.edit);
        assert(document.getText().startsWith('from shapes import Point, area;'));
        await waitFor('only a unused variable', () => vscode.languages.getDiagnostics(document.uri).every(x => x.message === "The variable 'size' is never used"));
    },
    async 'completes fields'({ document, editor, find }) {
        await editor.edit(edit => edit.insert(find('\n}\n'), '\n    let x = p.;'));
        const at = find('p.;').translate(0, 2);
        const list = await run('vscode.executeCompletionItemProvider', document.uri, at, '.');
        assert.deepStrictEqual(list.items.map(x => x.label.label ?? x.label).filter(x => x.length === 1).sort(), ['x', 'y']);
        await editor.edit(edit => edit.insert(at, 'x'));
    },
    async 'shows what a name is'({ document, find }) {
        const hovers = await run('vscode.executeHoverProvider', document.uri, find('area(p)'));
        assert(hovers.some(x => x.contents.some(y => y.value.includes('func area(p: Point): int'))));
    },
    async 'goes to a declaration'({ document, find }) {
        const places = await run('vscode.executeDefinitionProvider', document.uri, find('area(p)'));
        assert.strictEqual(path.basename((places[0].uri ?? places[0].targetUri).fsPath), 'shapes.cz');
    },
    async 'helps with arguments'({ document, find }) {
        const help = await run('vscode.executeSignatureHelpProvider', document.uri, find('p);'), '(');
        assert.strictEqual(help.signatures[0].label, 'area(p: Point): int');
    },
    async 'renames in all files'({ document, find }) {
        const edit = await run('vscode.executeDocumentRenameProvider', document.uri, find('area(p)'), 'find_area');
        assert.strictEqual(edit.size, 2);
        await assert.rejects(async () => run('vscode.executeDocumentRenameProvider', document.uri, find('area(p)'), 'while'));
    },
    async 'extracts a function'({ document, find }) {
        const start = find('area(p)');
        const actions = await run('vscode.executeCodeActionProvider', document.uri, new vscode.Range(start, start.translate(0, 7)), 'refactor.extract');
        assert.deepStrictEqual(actions.map(x => x.title), ['Extract to a variable', 'Extract to a function']);
    },
    async 'has symbols, folding, hints and colors'({ document }) {
        assert.strictEqual((await run('vscode.executeDocumentSymbolProvider', document.uri))[0].name, 'main');
        assert((await run('vscode.executeWorkspaceSymbolProvider', 'area')).some(x => x.name === 'area'));
        assert((await run('vscode.executeFoldingRangeProvider', document.uri)).length > 0);
        assert((await run('vscode.executeInlayHintProvider', document.uri, new vscode.Range(0, 0, 100, 0))).length > 0);
        assert((await run('vscode.provideDocumentSemanticTokens', document.uri)).data.length > 0);
    },
    async 'works after a restart'({ document, find }) {
        await run('cz.restartServer');
        await waitFor('a hover', async () => (await run('vscode.executeHoverProvider', document.uri, find('area(p)'))).length > 0);
    }
};

exports.run = async () => {
    const document = await vscode.workspace.openTextDocument(path.join(vscode.workspace.workspaceFolders[0].uri.fsPath, 'main.cz'));
    const editor = await vscode.window.showTextDocument(document);
    assert.strictEqual(document.languageId, 'cz');
    const find = text => document.positionAt(document.getText().indexOf(text));
    for (const [name, step] of Object.entries(steps)) {
        try { await step({ document, editor, find }); } catch (error) { throw new Error(`The extension ${name}: ${error.message}`); }
        console.log(`ok: ${name}`);
    }
};
