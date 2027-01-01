'use strict';

// Run with verify.py --host against a freshly unpacked VSIX.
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

async function edit(uri, text) {
    const editor = await vscode.window.showTextDocument(uri, vscode.ViewColumn.One);
    const doc = editor.document;
    const range = new vscode.Range(doc.positionAt(0), doc.positionAt(doc.getText().length));
    assert.ok(await editor.edit(builder => builder.replace(range, text)));
    assert.ok(await doc.save());
}

exports.run = async () => {
    const { commands, window, workspace, languages, Uri } = vscode;
    const folder = workspace.workspaceFolders[0].uri.fsPath;
    const sandbox = path.dirname(folder);
    assert.equal(path.dirname(sandbox), path.resolve(__dirname, '../../build'));
    assert.match(path.basename(sandbox), /^vsix-/);
    assert.equal(path.basename(folder), 'nested workspace');
    const root = path.join(folder, 'apps', 'counter with spaces');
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
        await commands.executeCommand('flintIgnite.doctor');
        await commands.executeCommand('flintIgnite.build');
        const output = path.join(root, 'build/ignite.ignit');
        assert.ok((await fs.stat(output)).size > 0);
        await assert.rejects(fs.stat(path.join(folder, 'build/ignite.ignit')), { code: 'ENOENT' });
        await commands.executeCommand('flintIgnite.check');
        assert.equal(languages.getDiagnostics(project).filter(d => d.source === 'Ignite').length, 0);
        const built = await fs.readFile(output);
        await fs.writeFile(output, 'keep this marker');
        await commands.executeCommand('flintIgnite.preview');
        await until(() => window.tabGroups.all.some(group =>
            group.tabs.some(tab => tab.label === 'Ignite Preview')), 'Missing preview tab');
        const scenario = Uri.file(path.join(root, 'scenario.json'));
        await window.showTextDocument(scenario, vscode.ViewColumn.One);
        await commands.executeCommand('flintIgnite.scenario');
        await until(() => window.tabGroups.all.some(group =>
            group.tabs.some(tab => tab.label === 'Ignite Scenario · scenario.json')), 'Missing scenario preview');
        await edit(scenario, '{"steps":[\n {"op":"expect_text","text":"wrong"}]}');
        await commands.executeCommand('flintIgnite.scenario');
        await until(() => languages.getDiagnostics(scenario).some(d => d.source === 'Ignite' &&
            d.range.start.line === 1 && d.range.start.character === 2), 'Missing scenario step diagnostic');
        assert.equal(await fs.readFile(output, 'utf8'), 'keep this marker');
        await fs.writeFile(output, built);
        await window.showTextDocument(project, vscode.ViewColumn.One);
        await commands.executeCommand('flintIgnite.schema');
        await commands.executeCommand('flintIgnite.schema');
        assert.equal(workspace.getConfiguration('json', project).get('schemas').length, 1);
        const foreign = Uri.file(path.join(folder, 'project.json'));
        await window.showTextDocument(foreign, vscode.ViewColumn.One);
        await commands.executeCommand('flintIgnite.build');
        await assert.rejects(fs.stat(path.join(folder, 'build/ignite.ignit')), { code: 'ENOENT' });
        const invalid = text.replace('"example.counter"', '"test..host"');
        await edit(project, invalid);
        await until(() => languages.getDiagnostics(project).some(d => d.range.start.line === 1),
            'Missing schema diagnostic');
        assert.deepEqual(languages.getDiagnostics(foreign), []);
        await edit(project, text.replace('{', '{\n  "extra": 1,'));
        await commands.executeCommand('flintIgnite.build');
        await until(() => languages.getDiagnostics(project).some(d => d.source === 'Ignite' &&
            d.range.start.line === 1 && d.range.start.character === 2), 'Missing CLI diagnostic');
        await edit(project, text);
        await commands.executeCommand('flintIgnite.build');
        assert.equal(languages.getDiagnostics(project).filter(d => d.source === 'Ignite').length, 0);
        await fs.writeFile(path.join(sandbox, 'host-passed'), 'ok', { flag: 'wx' });
    } finally {
        await fs.unlink(lua.fsPath);
    }
};
