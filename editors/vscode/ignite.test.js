'use strict';

const assert = require('node:assert/strict');
const test = require('node:test');
const fs = require('node:fs/promises');
const path = require('node:path');
const { sdk, nearestProject, build, preview, bitmap, location } = require('./ignite');
const root = path.resolve(__dirname, '../..');
const cli = path.join(root, 'build/sdk/bin/ignite');
const run = sdk(cli, process.env.IGNITE_TEST_PYTHON || '', true);

test('trust and absolute paths are required before execution', () => {
    const manifest = require('./package.json');
    for (const command of manifest.contributes.commands) {
        assert.equal(command.enablement, 'isWorkspaceTrusted');
    }
    for (const key of ['cliPath', 'pythonPath']) {
        assert.equal(manifest.contributes.configuration.properties['flintIgnite.' + key].scope, 'machine');
    }
    assert.throws(() => sdk(cli, '', false), /trusted/);
    assert.throws(() => sdk('ignite', '', true), /absolute/);
    assert.throws(() => sdk(cli, './python', true), /absolute/);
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
    await fs.writeFile(parent, '{}');
    assert.equal(await nearestProject(file, nested), undefined);
    assert.equal(await nearestProject(file, dir), parent);
    await fs.writeFile(child, '{}');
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
    const clock = await preview(output, run, { component: 'main', time: '12:34', locale: 'ru' });
    assert.equal(clock.frame.toString('ascii', 0, 2), 'BM');
    assert.equal(JSON.parse(clock.report).frames, 1);
    const other = await preview(output, run, { time: '07:42', locale: 'en' });
    assert.notDeepEqual(clock.frame, other.frame);
    await assert.rejects(preview(output, run, { component: 'missing' }));
    await assert.rejects(preview(output, run, { time: '25:00' }), /--time/);
    for (const name of ['project.json', 'main.lua']) {
        await fs.copyFile(path.join(root, 'examples/counter', name), path.join(folder, name));
    }
    await build(source, run);
    const initial = await preview(output, run);
    const scenario = path.join(folder, 'press twice.json');
    await fs.copyFile(path.join(root, 'examples/counter/scenario.json'), scenario);
    const result = await preview(output, run, { scenario });
    const steps = JSON.parse(await fs.readFile(scenario, 'utf8')).steps;
    assert.equal(JSON.parse(result.report).frames, steps.length);
    assert.notDeepEqual(result.frame, initial.frame);
    const invalid = '{"steps":[{"op":"advance","ms":1},\n  {"op":"expect_text","text":"wrong"}]}';
    await fs.writeFile(scenario, invalid);
    await assert.rejects(preview(output, run, { scenario }), error => {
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
    await assert.rejects(preview(output, run));
    assert.deepEqual(await fs.readdir(path.dirname(output)), ['ignite.ignit']);
});
