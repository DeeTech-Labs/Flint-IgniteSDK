'use strict';

// Run after installing the SDK into build/sdk and packaging the extension.
// Extract the VSIX into build/vscode with python -m zipfile -e and copy
// examples/counter/{project.json,main.lua} into a disposable build/host.
// Set flintIgnite.cliPath in the isolated profile to the installed bin/ignite.
// From the SDK root, with an absolute TMPDIR under temp/, run:
// code --user-data-dir "$PWD/temp/host" --extensions-dir "$PWD/temp/host-extensions" \
//   --extensionDevelopmentPath="$PWD/build/vscode/extension" \
//   --extensionTestsPath="$PWD/editors/vscode/host.test.js" --wait --verbose "$PWD/build/host"
// Trust the disposable workspace to exercise SDK commands.
const assert = require('node:assert/strict');
const fs = require('node:fs/promises');
const path = require('node:path');
const vscode = require('vscode');

async function until(predicate, failure) {
    for (let i = 0; i < 100; i++) {
        if (await predicate()) return;
        await new Promise(resolve => setTimeout(resolve, 150));
    }
    assert.fail(failure);
}

exports.run = async () => {
    const { commands, window, workspace, languages, Uri } = vscode;
    const root = workspace.workspaceFolders[0].uri.fsPath;
    assert.equal(root, path.resolve(__dirname, '../../build/host'));
    const project = Uri.file(path.join(root, 'project.json'));
    const text = await fs.readFile(project.fsPath, 'utf8');
    assert.equal(JSON.parse(text).id, 'example.counter');
    const lua = Uri.file(path.join(root, 'sample.lua'));
    await fs.writeFile(lua.fsPath, 'ignite.sensors.', { flag: 'wx' });
    try {
        await window.showTextDocument(lua);
        await until(async () => {
            const result = await commands.executeCommand('vscode.executeCompletionItemProvider',
                lua, new vscode.Position(0, 15));
            return result.items.some(item => item.detail?.startsWith('ignite.sensors.read('));
        }, 'Missing Lua completions');
        await window.showTextDocument(project);
        await commands.executeCommand('flintIgnite.build');
        const output = path.join(root, 'build/ignite.ignit');
        assert.ok((await fs.stat(output)).size > 0);
        await commands.executeCommand('flintIgnite.check');
        assert.equal(languages.getDiagnostics(project).filter(d => d.source === 'Ignite').length, 0);
        await commands.executeCommand('flintIgnite.preview');
        await until(() => window.tabGroups.all.some(group =>
            group.tabs.some(tab => tab.label === 'Ignite Preview')), 'Missing preview tab');
        await window.showTextDocument(project, vscode.ViewColumn.One);
        const invalid = text.replace('"example.counter"', '"test..host"');
        await fs.writeFile(project.fsPath, invalid);
        await until(() => languages.getDiagnostics(project).some(d => d.range.start.line === 1),
            'Missing schema diagnostic');
        await fs.writeFile(project.fsPath, '{\n  "id": }');
        await commands.executeCommand('flintIgnite.build');
        await until(() => languages.getDiagnostics(project).some(d => d.source === 'Ignite' &&
            d.range.start.line === 1 && d.range.start.character === 8), 'Missing CLI diagnostic');
        await fs.writeFile(project.fsPath, text);
        await commands.executeCommand('flintIgnite.build');
        assert.equal(languages.getDiagnostics(project).filter(d => d.source === 'Ignite').length, 0);
        console.log('Ignite extension host checks passed');
    } finally {
        await fs.writeFile(project.fsPath, text);
        await fs.unlink(lua.fsPath);
    }
};
