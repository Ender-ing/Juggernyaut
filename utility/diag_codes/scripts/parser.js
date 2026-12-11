'use strict';

const fs = require('fs');
const path = require('path');
const { execFileSync } = require('child_process');

function findTreeSitterCli(grammarDir) {
    const candidates = [
        path.join(grammarDir, 'node_modules', 'tree-sitter-cli', 'cli.js'),
        path.resolve(grammarDir, '..', '..', 'extensions', 'tree-sitter-jug', 'node_modules', 'tree-sitter-cli', 'cli.js'),
    ];
    for (const candidate of candidates) {
        if (fs.existsSync(candidate)) {
            return candidate;
        }
    }
    throw new Error(`Could not find tree-sitter-cli. Run 'npm install' in ${grammarDir}.`);
}

function ensureParserGenerated(tsCliJs, grammarDir) {
    const parserC = path.join(grammarDir, 'src', 'parser.c');
    const grammarJs = path.join(grammarDir, 'grammar.js');
    const needsGen = !fs.existsSync(parserC) ||
        fs.statSync(grammarJs).mtimeMs > fs.statSync(parserC).mtimeMs;

    if (needsGen) {
        execFileSync(process.execPath, [tsCliJs, 'generate'], {
            cwd: grammarDir,
            stdio: 'inherit'
        });
    }
}

function buildLineStarts(buf) {
    const lineStarts = [0];
    for (let i = 0; i < buf.length; i++) {
        if (buf[i] === 0x0a) {
            lineStarts.push(i + 1);
        }
    }
    return lineStarts;
}

function parseXmlTree(xml, content) {
    const buf = Buffer.from(content, 'utf8');
    const lineStarts = buildLineStarts(buf);

    function sliceText(srow, scol, erow, ecol) {
        const start = (lineStarts[srow] ?? buf.length) + scol;
        const end = (lineStarts[erow] ?? buf.length) + ecol;
        return buf.subarray(start, end).toString('utf8');
    }

    const root = { type: 'ROOT', children: [] };
    const stack = [root];
    const tagRe = /<(\/?)([A-Za-z0-9_:-]+)([^>]*?)(\/?)>/g;
    const attrRe = /([A-Za-z0-9_:-]+)="([^"]*)"/g;

    let match;
    while ((match = tagRe.exec(xml)) !== null) {
        const [, isClose, tagName, attrStr, isSelfClose] = match;
        if (tagName.startsWith('?')) continue;

        if (isClose) {
            if (stack.length > 1) stack.pop();
            continue;
        }

        const attrs = {};
        let am;
        while ((am = attrRe.exec(attrStr)) !== null) {
            attrs[am[1]] = am[2];
        }

        const srow = attrs.srow !== undefined ? parseInt(attrs.srow, 10) : 0;
        const scol = attrs.scol !== undefined ? parseInt(attrs.scol, 10) : 0;
        const erow = attrs.erow !== undefined ? parseInt(attrs.erow, 10) : 0;
        const ecol = attrs.ecol !== undefined ? parseInt(attrs.ecol, 10) : 0;

        const node = {
            type: tagName,
            field: attrs.field || null,
            startPosition: { row: srow, column: scol },
            endPosition: { row: erow, column: ecol },
            text: sliceText(srow, scol, erow, ecol),
            children: [],
            childForFieldName(name) {
                return this.children.find(c => c.field === name) || null;
            }
        };

        stack[stack.length - 1].children.push(node);
        if (!isSelfClose) {
            stack.push(node);
        }
    }

    return root.children[0] || null;
}

/**
 * Creates a Tree-sitter parser instance bound to `grammarDir`.
 */
function createParser(grammarDir) {
    const tsCliJs = findTreeSitterCli(grammarDir);
    ensureParserGenerated(tsCliJs, grammarDir);

    return {
        parseFile(filePath, content) {
            let stdout = '';
            try {
                stdout = execFileSync(process.execPath, [tsCliJs, 'parse', '--xml', filePath], {
                    cwd: grammarDir,
                    encoding: 'utf8',
                    maxBuffer: 32 * 1024 * 1024,
                    stdio: ['ignore', 'pipe', 'pipe']
                });
            } catch (err) {
                // tree-sitter exits with code 1 when syntax errors exist,
                // but still writes the full XML tree (including <ERROR>/<MISSING>).
                if (err.stdout) {
                    stdout = err.stdout.toString('utf8');
                } else {
                    if (err.stderr) console.error(err.stderr.toString('utf8'));
                    throw err;
                }
            }

            return parseXmlTree(stdout, content);
        }
    };
}

module.exports = { createParser };
