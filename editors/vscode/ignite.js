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

function isIgnite(project) {
    return typeof project?.id === 'string' && typeof project.publisher === 'string' &&
        Array.isArray(project.components) && !Object.hasOwn(project, '$schema');
}

// Older releases wrote only the URL and fileMatch. A generic project.schema.json
// elsewhere can be a different schema, even if its file no longer exists.
const installedSchema = /^file:\/\/[^?#]*\/deetech-labs\.flint-ignite-\d+\.\d+\.\d+(?:[-+][\w.-]+)?\/project\.schema\.json$/i;

function enableProjectSchema(schemas, pattern, url) {
    const updated = [];
    let active = false;
    for (const item of schemas) {
        const matches = Array.isArray(item?.fileMatch) && item.fileMatch.includes(pattern);
        const owned = matches && item.schema === undefined && typeof item.url === 'string' &&
            (item.flintIgnite === true || item.url === url || installedSchema.test(item.url));
        if (!owned) {
            updated.push(item);
            continue;
        }
        if (!active && item.url === url && item.flintIgnite === true) {
            updated.push(item);
            active = true;
            continue;
        }
        const others = item.fileMatch.filter(match => match !== pattern);
        if (others.length) updated.push({ ...item, fileMatch: others });
    }
    if (!active) updated.push({ fileMatch: [pattern], url, flintIgnite: true });
    return updated.length === schemas.length && updated.every((entry, i) => entry === schemas[i])
        ? schemas : updated;
}

async function readProject(file) {
    try {
        if (!(await fs.lstat(file)).isFile()) return;
        const project = JSON.parse(await fs.readFile(file, 'utf8'));
        if (isIgnite(project)) return project;
    } catch (error) {
        if (error.code !== 'ENOENT' && !(error instanceof SyntaxError)) throw error;
    }
}

async function nearestProject(file, root) {
    let folder = path.dirname(file);
    while (true) {
        const relative = path.relative(root, folder);
        if (relative === '..' || relative.startsWith('..' + path.sep) || path.isAbsolute(relative)) {
            return undefined;
        }
        const project = path.join(folder, 'project.json');
        if (await readProject(project)) return project;
        if (!relative) return undefined;
        folder = path.dirname(folder);
    }
}

async function outputState(file) {
    let info;
    try {
        info = await fs.lstat(file, { bigint: true });
    } catch (error) {
        if (error.code === 'ENOENT') return;
        throw error;
    }
    if (!info.isFile() || info.nlink !== 1n) {
        throw new Error('Refusing to replace a link or special file: ' + file);
    }
    return [info.dev, info.ino, info.ctimeNs, info.size].join(':');
}

async function withPackage(project, run, consume) {
    const root = path.dirname(project);
    const folder = path.join(root, 'build');
    await fs.mkdir(folder, { recursive: true });
    if (!(await fs.lstat(folder)).isDirectory()) throw new Error('Use a real build directory.');
    const output = path.join(folder, 'ignite.ignit');
    const manifest = JSON.parse(await fs.readFile(project, 'utf8'));
    // Resource previews are independent CLI outputs, even when the package is staged.
    for (const resource of manifest.resources || []) {
        if (resource.format !== 'image' || !resource.preview) continue;
        const target = path.resolve(root, resource.preview);
        if (target === output) throw new Error('Image preview conflicts with ' + output);
        try {
            const [image, destination] = await Promise.all([fs.stat(target), fs.stat(output)]);
            if (image.dev === destination.dev && image.ino === destination.ino) {
                throw new Error('Image preview conflicts with ' + output);
            }
        } catch (error) {
            if (error.code !== 'ENOENT') throw error;
        }
    }
    const dir = await fs.mkdtemp(path.join(folder, 'ignite-'));
    try {
        const candidate = path.join(dir, 'package.ignit');
        const report = await run('build', project, candidate);
        return await consume(candidate, report, output);
    } finally {
        await fs.rm(dir, { recursive: true, force: true });
    }
}

async function build(project, run) {
    return withPackage(project, run, async (candidate, report, output) => {
        const previous = await outputState(output);
        if (previous === undefined) {
            // Exclusive creation keeps a file published concurrently by another process.
            await fs.link(candidate, output);
        } else {
            const next = JSON.parse(report);
            let current;
            try {
                current = JSON.parse(await run('check', output));
            } catch (error) {
                throw new Error('Cannot verify existing package ' + output + ': ' + error.message);
            }
            if (!next.id || !next.publisher || current.id !== next.id || current.publisher !== next.publisher) {
                throw new Error('Existing package belongs to another project or publisher: ' + output);
            }
            if (await outputState(output) !== previous) {
                throw new Error('Output changed during validation: ' + output);
            }
            await fs.rename(candidate, output);
        }
        return { output, report };
    });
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

async function preview(project, run, { scenario, component, time, locale } = {}) {
    const args = scenario ? ['--scenario', scenario] : ['--frames', '1', '--press-every', '0'];
    if (component) args.push('--component=' + component);
    if (time) args.push('--time=' + time);
    if (locale) args.push('--locale=' + locale);
    return withPackage(project, run, async candidate => {
        const image = path.join(path.dirname(candidate), 'preview.ppm');
        try {
            const report = await run('run', candidate, ...args, '--image', image);
            return { frame: bitmap(await fs.readFile(image)), report };
        } catch (error) {
            if (scenario) error.scenario = scenario;
            throw error;
        }
    });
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

module.exports = {
    sdk, isIgnite, enableProjectSchema, readProject, nearestProject, build, preview, bitmap, location
};
