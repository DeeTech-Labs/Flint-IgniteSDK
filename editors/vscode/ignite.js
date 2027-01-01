'use strict';

const { execFile } = require('node:child_process');
const fs = require('node:fs/promises');
const path = require('node:path');
const { promisify } = require('node:util');
const execute = promisify(execFile);

function sdk(cli, python, trusted) {
    if (!trusted) throw new Error('Ignite requires a trusted workspace.');
    if (!path.isAbsolute(cli) || (python && !path.isAbsolute(python))) {
        throw new Error('Set flintIgnite.cliPath and any Python override to absolute paths in User Settings.');
    }
    const interpreter = python || (process.platform === 'win32' ? 'python.exe' : 'python3');
    return async (...args) => {
        try {
            const result = await execute(interpreter, ['-E', '-B', cli, ...args], {
                cwd: path.dirname(cli), shell: false, windowsHide: true,
                timeout: 120000, maxBuffer: 1024 * 1024
            });
            return result.stdout.trim();
        } catch (error) {
            if (error.killed) throw new Error('Ignite stopped after exceeding the time or output limit.');
            throw new Error(error.stderr?.trim() || error.stdout?.trim() || error.message);
        }
    };
}

async function nearestProject(file, root) {
    let folder = path.dirname(file);
    while (true) {
        const relative = path.relative(root, folder);
        if (relative === '..' || relative.startsWith('..' + path.sep) || path.isAbsolute(relative)) {
            return undefined;
        }
        const project = path.join(folder, 'project.json');
        try {
            if ((await fs.stat(project)).isFile()) return project;
        } catch (error) {
            if (error.code !== 'ENOENT') throw error;
        }
        if (!relative) return undefined;
        folder = path.dirname(folder);
    }
}

async function build(project, run) {
    const folder = path.join(path.dirname(project), 'build');
    await fs.mkdir(folder, { recursive: true });
    if (!(await fs.lstat(folder)).isDirectory()) throw new Error('Use a real build directory.');
    const output = path.join(folder, 'ignite.ignit');
    const report = await run('build', project, output);
    return { output, report };
}

// The runner emits a fixed P6 RGB frame. BMP stores padded BGR rows, top down here.
function bitmap(frame) {
    const header = Buffer.from('P6\n280 240\n255\n');
    const size = 280 * 240 * 3;
    if (frame.length !== header.length + size || !frame.subarray(0, header.length).equals(header)) {
        throw new Error('Expected a 280×240 P6 frame from ignite-run.');
    }
    const bmp = Buffer.alloc(54 + size);
    bmp.write('BM');
    bmp.writeUInt32LE(bmp.length, 2);
    bmp.writeUInt32LE(54, 10);
    bmp.writeUInt32LE(40, 14);
    bmp.writeInt32LE(280, 18);
    bmp.writeInt32LE(-240, 22);
    bmp.writeUInt16LE(1, 26);
    bmp.writeUInt16LE(24, 28);
    for (let i = 0; i < size; i += 3) {
        bmp[54 + i] = frame[header.length + i + 2];
        bmp[55 + i] = frame[header.length + i + 1];
        bmp[56 + i] = frame[header.length + i];
    }
    return bmp;
}

async function preview(output, run, { scenario, component, time, locale } = {}) {
    const args = scenario ? ['--scenario', scenario] : ['--frames', '1', '--press-every', '0'];
    if (component) args.push('--component=' + component);
    if (time) args.push('--time=' + time);
    if (locale) args.push('--locale=' + locale);
    const dir = await fs.mkdtemp(path.join(path.dirname(output), 'frame-'));
    try {
        const image = path.join(dir, 'preview.ppm');
        const report = await run('run', output, ...args, '--image', image);
        return { frame: bitmap(await fs.readFile(image)), report };
    } finally {
        await fs.rm(dir, { recursive: true, force: true });
    }
}

function location(message, source) {
    const position = /line (\d+) column (\d+)/.exec(message);
    if (position) {
        const line = Number(position[1]) - 1;
        const text = source.split('\n')[line] || '';
        return [line, Array.from(text).slice(0, Number(position[2]) - 1).join('').length];
    }
    const key = /unknown project fields: ([a-zA-Z0-9_]+)/.exec(message);
    const step = /Scenario failed at step (\d+)/.exec(message);
    let offset;
    if (step) {
        // The runner numbers operations from one, including multi-line JSON objects.
        const operations = [...source.matchAll(/"op"\s*:/g)];
        offset = operations[Number(step[1]) - 1]?.index;
    } else if (key) {
        offset = source.indexOf(JSON.stringify(key[1]));
    }
    if (offset >= 0) {
        const lines = source.slice(0, offset).split('\n');
        return [lines.length - 1, lines.at(-1).length];
    }
    return [0, 0];
}

module.exports = { sdk, nearestProject, build, preview, bitmap, location };
