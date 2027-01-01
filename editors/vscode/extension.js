'use strict';

const vscode = require('vscode');
const path = require('node:path');
const fs = require('node:fs/promises');
const ignite = require('./ignite');
const api = require('./api.json');
const { window, workspace, languages, Uri } = vscode;

function completions(document, position) {
    const before = document.lineAt(position.line).text.slice(0, position.character);
    const match = /(?:^|[^\w.:])ignite\.((?:\w+\.)?)(\w*)$/.exec(before);
    if (!match) return [];
    const prefix = match[1];
    const entries = new Map();
    for (const [name, [args, help]] of Object.entries(api)) {
        if (!name.startsWith(prefix + match[2])) continue;
        const [label, member] = name.slice(prefix.length).split('.');
        const kind = member ? vscode.CompletionItemKind.Module : vscode.CompletionItemKind.Function;
        const item = new vscode.CompletionItem(label, kind);
        if (!member) {
            item.detail = 'ignite.' + name + '(' + args + ')';
            item.documentation = help;
        }
        entries.set(label, item);
    }
    return [...entries.values()];
}

async function selectProject(active) {
    if (active?.scheme === 'file' && path.basename(active.fsPath) === 'project.json') return active;
    const root = active?.scheme === 'file' && workspace.getWorkspaceFolder(active);
    if (root) {
        const nearest = await ignite.nearestProject(active.fsPath, root.uri.fsPath);
        if (nearest) return Uri.file(nearest);
    }
    const projects = await workspace.findFiles('**/project.json');
    if (projects.length === 1) return projects[0];
    if (projects.length > 1) {
        const choice = await window.showQuickPick(projects.map(uri => ({
            label: workspace.asRelativePath(uri, true), uri
        })), { title: 'Select Ignite project' });
        return choice?.uri;
    }
    const files = await window.showOpenDialog({ canSelectMany: false, filters: { Project: ['json'] } });
    return files?.[0];
}

async function initialize(run) {
    const folder = await window.showSaveDialog({ title: 'New Ignite project directory', saveLabel: 'Create folder' });
    if (!folder) return;
    if (folder.scheme !== 'file') throw new Error('Choose a local directory.');
    const id = await window.showInputBox({ prompt: 'Project ID', placeHolder: 'example.clock' });
    if (!id) return;
    const publisher = await window.showInputBox({ prompt: 'Publisher ID' });
    if (!publisher) return;
    await run('init', folder.fsPath, '--id=' + id, '--publisher=' + publisher);
    await window.showTextDocument(Uri.file(path.join(folder.fsPath, 'project.json')));
}

async function selectScenario(active, folder) {
    if (active?.scheme === 'file' && active.fsPath.endsWith('.json') &&
        path.basename(active.fsPath) !== 'project.json') return active;
    const candidate = Uri.file(path.join(folder, 'scenario.json'));
    try {
        if ((await fs.stat(candidate.fsPath)).isFile()) return candidate;
    } catch (error) {
        if (error.code !== 'ENOENT') throw error;
    }
    const files = await window.showOpenDialog({
        defaultUri: Uri.file(folder), title: 'Select Ignite scenario', filters: { Scenario: ['json'] }
    });
    return files?.[0];
}

async function showPreview(project, output, run, settings, scenario, log) {
    const { components } = JSON.parse(await fs.readFile(project.fsPath, 'utf8'));
    const screens = components.filter(c => ['app', 'watchface'].includes(c.type));
    let component;
    if (screens.length > 1) {
        component = await window.showQuickPick(screens.map(c => c.id), { title: 'Select Ignite component' });
        if (!component) return;
    }
    const { frame, report } = await ignite.preview(output, run, {
        component, scenario: scenario?.fsPath,
        time: settings.get('previewTime'), locale: settings.get('previewLocale')
    });
    log.appendLine(report);
    const title = scenario ? 'Ignite Scenario · ' + path.basename(scenario.fsPath) : 'Ignite Preview';
    const panel = window.createWebviewPanel('flintIgnite.frame', title,
        vscode.ViewColumn.Beside, { enableScripts: false, localResourceRoots: [] });
    panel.webview.html = '<!doctype html><html><head>' +
        '<meta http-equiv="Content-Security-Policy" content="default-src \'none\'; img-src data:">' +
        '</head><body><img alt="Simulated frame" src="data:image/bmp;base64,' +
        frame.toString('base64') + '"></body></html>';
}

function activate(context) {
    const diagnostics = languages.createDiagnosticCollection('ignite');
    const log = window.createOutputChannel('Ignite');
    context.subscriptions.push(diagnostics, log,
        languages.registerCompletionItemProvider({ language: 'lua', scheme: 'file' },
            { provideCompletionItems: completions }, '.'));

    let busy = false;
    async function command(operation) {
        if (busy) {
            void window.showInformationMessage('An Ignite command is already running.');
            return;
        }
        busy = true;
        let source;
        try {
            const settings = workspace.getConfiguration('flintIgnite');
            const run = ignite.sdk(settings.get('cliPath'), settings.get('pythonPath'), workspace.isTrusted);
            if (operation === 'doctor') {
                log.appendLine(await run('doctor'));
                log.show(true);
                return;
            }
            if (operation === 'init') {
                await initialize(run);
                return;
            }
            const active = window.activeTextEditor?.document.uri;
            const direct = operation === 'check' && active?.fsPath.endsWith('.ignit');
            source = direct ? active : await selectProject(active);
            if (!source) return;
            if (source.scheme !== 'file') throw new Error('Choose a local file.');
            const folder = path.dirname(source.fsPath);
            let scenario;
            if (operation === 'scenario') {
                scenario = await selectScenario(active, folder);
                if (!scenario) return;
                if (scenario.scheme !== 'file') throw new Error('Choose a local scenario.');
            }
            const dirty = workspace.textDocuments.find(doc => doc.isDirty && doc.uri.scheme === 'file' &&
                (doc.uri.fsPath.startsWith(folder + path.sep) || doc.uri.fsPath === scenario?.fsPath));
            if (dirty) throw new Error('Save changes before running Ignite: ' + dirty.fileName);
            diagnostics.delete(source);
            await window.withProgress({ location: vscode.ProgressLocation.Notification,
                title: 'Ignite · ' + operation }, async () => {
                if (operation === 'check') {
                    const file = direct ? source.fsPath : path.join(folder, 'build', 'ignite.ignit');
                    log.appendLine(await run('check', file));
                } else {
                    const { output, report } = await ignite.build(source.fsPath, run);
                    log.appendLine(output + '\n' + report);
                    if (operation === 'preview' || scenario) {
                        const project = source;
                        if (scenario) {
                            diagnostics.delete(scenario);
                            source = scenario;
                        }
                        await showPreview(project, output, run, settings, scenario, log);
                        return;
                    }
                }
                log.show(true);
            });
        } catch (error) {
            const message = error.message;
            log.appendLine(message);
            if (source?.scheme === 'file') {
                const text = source.fsPath.endsWith('.json') ? await fs.readFile(source.fsPath, 'utf8').catch(() => '') : '';
                const [line, column] = ignite.location(message, text);
                const diagnostic = new vscode.Diagnostic(new vscode.Range(line, column, line, column + 1),
                    message, vscode.DiagnosticSeverity.Error);
                diagnostic.source = 'Ignite';
                diagnostics.set(source, [diagnostic]);
            }
            void window.showErrorMessage(message, 'Show output').then(action => {
                if (action) log.show(true);
            });
        } finally {
            busy = false;
        }
    }
    for (const entry of context.extension.packageJSON.contributes.commands) {
        const name = entry.command.split('.')[1];
        context.subscriptions.push(vscode.commands.registerCommand(entry.command, () => command(name)));
    }
}

module.exports = { activate };
