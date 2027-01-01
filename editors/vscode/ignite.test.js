'use strict';

const assert = require('node:assert/strict');
const test = require('node:test');
const fs = require('node:fs/promises');
const path = require('node:path');
const { pathToFileURL } = require('node:url');
const { sdk, enableProjectSchema, nearestProject, build, preview, bitmap, location } = require('./ignite');
const root = path.resolve(__dirname, '../..');
const cli = path.join(root, 'build/sdk/bin/ignite');
const run = sdk(cli, process.env.IGNITE_TEST_PYTHON || '', true);

test('trust and absolute paths are required before execution', () => {
    const manifest = require('./package.json');
    for (const command of manifest.contributes.commands) {
        assert.match(command.enablement, /^isWorkspaceTrusted\b/);
    }
    for (const key of ['cliPath', 'pythonPath']) {
        assert.equal(manifest.contributes.configuration.properties['flintIgnite.' + key].scope, 'machine');
    }
    assert.throws(() => sdk(cli, '', false), /trusted/);
    assert.throws(() => sdk('ignite', '', true), /absolute/);
    assert.throws(() => sdk(cli, './python', true), /absolute/);
});

test('schema follows a moved installation without changing unrelated mappings', async t => {
    const dir = await fs.mkdtemp(path.join(root, 'build/schema move-'));
    t.after(() => fs.rm(dir, { recursive: true, force: true }));
    const first = path.join(dir, 'install A');
    const second = path.join(dir, 'install B');
    await fs.mkdir(first);
    await fs.copyFile(path.join(root, 'spec/project.schema.json'), path.join(first, 'project.schema.json'));
    const pattern = '${workspaceFolder}/apps/counter/project.json';
    const url = folder => pathToFileURL(path.join(folder, 'project.schema.json')).href;
    const unrelated = [
        { fileMatch: [pattern], url: url(dir) },
        { fileMatch: [pattern], schema: { type: 'object' } },
        { fileMatch: ['${workspaceFolder}/other/project.json'], url: url(first), flintIgnite: true }
    ];
    const initial = enableProjectSchema(unrelated, pattern, url(first));
    assert.equal(initial.length, 4);
    await fs.rename(first, second);
    const moved = enableProjectSchema(initial, pattern, url(second));
    assert.equal(moved.length, 4);
    assert.deepEqual(moved.slice(0, 3), unrelated);
    assert.equal(moved[3].url, url(second));
    assert.deepEqual(moved[3].fileMatch, [pattern]);
    await fs.access(new URL(moved[3].url));
    assert.equal(enableProjectSchema(moved, pattern, url(second)), moved);
});

test('schema update removes stale versions and duplicates only for the selected manifest', () => {
    const pattern = '${workspaceFolder}/project.json';
    const other = '${workspaceFolder}/nested/project.json';
    const old = 'file:///C%3A/VS%20Code/DeeTech-Labs.flint-ignite-0.1.0-win32-x64/project.schema.json';
    const current = 'file:///extensions/deetech-labs.flint-ignite-0.2.0/project.schema.json';
    const foreign = { fileMatch: [pattern], url: old.replace('DeeTech-Labs', 'another') };
    const remote = { fileMatch: [pattern], url: old.replace('file:///', 'https://example.com/') };
    const shared = { fileMatch: [other, pattern], url: old };
    const active = { fileMatch: [pattern], url: current, flintIgnite: true };
    const schemas = [foreign, shared, remote, { fileMatch: [pattern], url: old }, active, active];
    assert.deepEqual(enableProjectSchema(schemas, pattern, current), [
        foreign, { fileMatch: [other], url: old }, remote, active
    ]);
});

test('diagnostics use zero-based UTF-16 positions', () => {
    assert.deepEqual(location('line 2 column 3', '{\n😀!}'), [1, 3]);
    assert.deepEqual(location('unknown project fields: extra', '{\n  "extra": 0}'), [1, 2]);
    assert.deepEqual(location('invalid_package', ''), [0, 0]);
});

test('P6 conversion rejects truncated and unexpected frames', () => {
    const header = Buffer.from('P6\n280 240\n255\n');
    const frame = Buffer.concat([header, Buffer.alloc(280 * 240 * 3)]);
    frame[header.length] = 255;
    assert.deepEqual([...bitmap(frame).subarray(54, 57)], [0, 0, 255]);
    assert.throws(() => bitmap(frame.subarray(1)));
    frame[1] = 0;
    assert.throws(() => bitmap(frame));
});

test('completion names match registered Lua functions', async () => {
    const cpp = await fs.readFile(path.join(root, 'src/lua_app.cpp'), 'utf8');
    const fields = [...cpp.matchAll(/lua_pushcfunction\(state, \w+\);\s*lua_setfield\(state, -2, "(\w+)"\)/g)];
    const names = Object.keys(require('./api.json')).map(name => name.split('.').at(-1));
    assert.deepEqual([...new Set(names)].sort(), [...new Set(fields.map(match => match[1]))].sort());
});

test('finds the closest project inside the workspace only', async t => {
    const dir = await fs.mkdtemp(path.join(root, 'build/nested test-'));
    t.after(() => fs.rm(dir, { recursive: true, force: true }));
    const nested = path.join(dir, 'nested');
    const file = path.join(nested, 'src', 'main.lua');
    await fs.mkdir(path.dirname(file), { recursive: true });
    const parent = path.join(dir, 'project.json');
    const child = path.join(nested, 'project.json');
    await fs.writeFile(parent, '{"name":"nx","targets":{}}');
    assert.equal(await nearestProject(file, dir), undefined);
    await fs.copyFile(path.join(root, 'examples/counter/project.json'), parent);
    assert.equal(await nearestProject(file, nested), undefined);
    assert.equal(await nearestProject(file, dir), parent);
    await fs.writeFile(child, '{"name":"nx","targets":{}}');
    assert.equal(await nearestProject(file, dir), parent);
    await fs.copyFile(parent, child);
    assert.equal(await nearestProject(file, dir), child);
    assert.equal(await nearestProject(parent, nested), undefined);
});

test('installed SDK includes preview providers', async () => {
    const result = JSON.parse(await run('doctor', '--json'));
    assert.equal(result.ok, true);
    assert.equal(result.checks.preview.ok, true);
});

test('installed SDK handles special paths, stale builds and validation failures', async t => {
    const label = process.platform === 'win32' ? 'test' : 'тест';
    const dir = await fs.mkdtemp(path.join(root, 'build/ignite test & (' + label + ') $-'));
    t.after(() => fs.rm(dir, { recursive: true, force: true }));
    const folder = path.join(dir, 'project');
    const source = path.join(folder, 'project.json');
    const args = ['init', folder, '--id=test.clock', '--publisher=test'];
    await run(...args);
    await assert.rejects(run(...args));
    const { output, report } = await build(source, run);
    assert.equal(JSON.parse(report).id, 'test.clock');
    assert.equal(JSON.parse(await run('check', output)).id, 'test.clock');
    const clock = await preview(source, run, { component: 'main', time: '12:34', locale: 'ru' });
    assert.equal(clock.frame.toString('ascii', 0, 2), 'BM');
    assert.equal(JSON.parse(clock.report).frames, 1);
    const other = await preview(source, run, { time: '07:42', locale: 'en' });
    assert.notDeepEqual(clock.frame, other.frame);
    await assert.rejects(preview(source, run, { component: 'missing' }));
    await assert.rejects(preview(source, run, { time: '25:00' }), /--time/);
    for (const name of ['project.json', 'main.lua']) {
        await fs.copyFile(path.join(root, 'examples/counter', name), path.join(folder, name));
    }
    const previous = await fs.readFile(output);
    await assert.rejects(build(source, run), /another project/);
    assert.deepEqual(await fs.readFile(output), previous);
    await fs.unlink(output);
    await build(source, run);
    await build(source, run);
    const initial = await preview(source, run);
    const scenario = path.join(folder, 'press twice.json');
    await fs.copyFile(path.join(root, 'examples/counter/scenario.json'), scenario);
    const result = await preview(source, run, { scenario });
    const steps = JSON.parse(await fs.readFile(scenario, 'utf8')).steps;
    assert.equal(JSON.parse(result.report).frames, steps.length);
    assert.notDeepEqual(result.frame, initial.frame);
    const invalid = '{"steps":[{"op":"advance","ms":1},\n  {"op":"expect_text","text":"wrong"}]}';
    await fs.writeFile(scenario, invalid);
    await assert.rejects(preview(source, run, { scenario }), error => {
        assert.match(error.message, /Scenario failed at step 2/);
        assert.deepEqual(location(error.message, invalid), [1, 3]);
        return true;
    });
    assert.deepEqual(await fs.readdir(path.dirname(output)), ['ignite.ignit']);
    const bytes = await fs.readFile(output);
    const original = await fs.readFile(source);
    await fs.writeFile(source, '{');
    await assert.rejects(build(source, run), /line 1 column/);
    assert.deepEqual(await fs.readFile(output), bytes);
    await fs.writeFile(output, 'invalid');
    await assert.rejects(run('check', output));
    await fs.writeFile(source, original);
    await assert.rejects(build(source, run), /Cannot verify/);
    assert.equal(await fs.readFile(output, 'utf8'), 'invalid');
    assert.deepEqual(await fs.readdir(path.dirname(output)), ['ignite.ignit']);
});

test('preview, scenario and build preserve markers and links', async t => {
    const dir = await fs.mkdtemp(path.join(root, 'build/marker test-'));
    t.after(() => fs.rm(dir, { recursive: true, force: true }));
    for (const name of ['project.json', 'main.lua', 'scenario.json']) {
        await fs.copyFile(path.join(root, 'examples/counter', name), path.join(dir, name));
    }
    const source = path.join(dir, 'project.json');
    const scenario = path.join(dir, 'scenario.json');
    const folder = path.join(dir, 'build');
    const output = path.join(folder, 'ignite.ignit');
    await fs.mkdir(folder);
    await fs.writeFile(output, 'keep me');
    await preview(source, run);
    await preview(source, run, { scenario });
    await assert.rejects(build(source, run), /Cannot verify/);
    assert.equal(await fs.readFile(output, 'utf8'), 'keep me');
    assert.deepEqual(await fs.readdir(folder), ['ignite.ignit']);

    const other = path.join(dir, 'marker');
    await fs.link(output, other);
    await assert.rejects(build(source, run), /link or special/);
    assert.equal((await fs.stat(other)).nlink, 2);
    if (process.platform !== 'win32') {
        await fs.unlink(output);
        await fs.symlink(other, output);
        await assert.rejects(build(source, run), /link or special/);
        assert.equal(await fs.readlink(output), other);
        assert.equal(await fs.readFile(other, 'utf8'), 'keep me');
        await fs.unlink(output);
        await fs.rmdir(folder);
        await fs.symlink(dir, folder);
        await assert.rejects(preview(source, run), /real build directory/);
        await assert.rejects(build(source, run), /real build directory/);
    }
});
