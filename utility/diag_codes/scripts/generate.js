#!/usr/bin/env node
/**
 * Pure diagnostic code generator.
 *
 * Usage:
 *   node scripts/generate.js <outputDir> <outputFilename> <scanDir> [scanDir2 ...]
 */

'use strict';

const fs = require('fs');
const path = require('path');
const { createParser } = require('./parser');

const DIAG_DIR = path.resolve(__dirname, '..');
const RED = '\x1b[31m';
const RESET = '\x1b[0m';

let hasErrors = false;

function reportError(msg, src, pos) {
    hasErrors = true;
    if (src !== undefined && pos !== undefined) {
        console.error(`${RED}ERROR: ${msg}\n    source: ${src}@${pos.row + 1}:${pos.column}${RESET}`);
    } else {
        console.error(`${RED}ERROR: ${msg}${RESET}`);
    }
}

function escapeQuotes(text) {
    return text.replace(/"/g, '\\"');
}

function checkSyntaxErrors(node, filePath) {
    if (!node) return;
    if (node.type === 'ERROR' || node.type === 'MISSING') {
        reportError(
            `${node.type === 'MISSING' ? 'missing expected token' : 'syntax error'} (${node.text || '<N/A>'})`,
            filePath,
            node.startPosition
        );
    }
    for (const child of node.children) {
        checkSyntaxErrors(child, filePath);
    }
}

function emitStaticCode(fullCode, staticNode, filePath) {
    const parts = [];
    let appendSpace = false;

    for (const lineNode of staticNode.children) {
        if (lineNode.type !== 'line') continue;
        if (appendSpace) parts.push(' ');
        else appendSpace = true;

        for (const item of lineNode.children) {
            if (item.type === 'line_content') {
                parts.push(escapeQuotes(item.text));
            } else if (item.type === 'line_call_escape' || item.type === 'line_slash_escape') {
                reportError('unexpected escape sequence', filePath, item.startPosition);
            } else if (item.type === 'variable_call') {
                reportError('unexpected variable reference', filePath, item.startPosition);
            }
        }
    }

    return `inline constexpr const char* CODE_${fullCode} = "${parts.join('')}";\n`;
}

function emitFunctionCode(fullCode, funcNode, filePath) {
    const usedVarNames = new Set();
    const params = [];

    for (const child of funcNode.children) {
        if (child.type !== 'variable_def') continue;
        const typeNode = child.childForFieldName('type') || child.children.find(c => c.type === 'variable_type');
        const nameNode = child.childForFieldName('name') || child.children.find(c => c.type === 'var_name');

        let cppType = '(INVALID_VARDEF_TYPE)';
        if (!typeNode) {
            reportError('expecting a valid variable type', filePath, child.startPosition);
        } else if (typeNode.children.some(c => c.type === 'typ_number')) {
            cppType = 'int';
        } else if (typeNode.children.some(c => c.type === 'typ_text')) {
            cppType = 'const std::string&';
        } else {
            reportError('unknown variable type', filePath, typeNode.startPosition);
        }

        let cppName = '(INVALID_VARDEF_NAME)';
        if (!nameNode) {
            reportError('expecting a valid variable name', filePath, child.startPosition);
        } else {
            if (usedVarNames.has(nameNode.text)) {
                reportError('reused variable name within a function definition', filePath, nameNode.startPosition);
            } else {
                usedVarNames.add(nameNode.text);
            }
            cppName = nameNode.text.slice(1); // strip leading '$'
        }

        params.push(`${cppType} ${cppName}`);
    }

    const fmtParts = [];
    const varCalls = [];
    let appendSpace = false;

    for (const lineNode of funcNode.children) {
        if (lineNode.type !== 'line') continue;
        if (appendSpace) fmtParts.push(' ');
        else appendSpace = true;

        for (const item of lineNode.children) {
            if (item.type === 'line_content') {
                fmtParts.push(escapeQuotes(item.text));
            } else if (item.type === 'line_call_escape') {
                fmtParts.push('$');
            } else if (item.type === 'line_slash_escape') {
                fmtParts.push('\\\\');
            } else if (item.type === 'variable_call') {
                if (!usedVarNames.has(item.text)) {
                    reportError(`referencing an undefined variable (${item.text})`, filePath, item.startPosition);
                }
                fmtParts.push('{}');
                varCalls.push(item.text.slice(1));
            }
        }
    }

    const formatArgs = [`"${fmtParts.join('')}"`, ...varCalls].join(', ');
    return [
        `FORCE_INLINE std::string CODE_${fullCode}(${params.join(', ')}) {`,
        `    return std::format(${formatArgs});`,
        `}`,
        ''
    ].join('\n');
}

function processDiagFile(parser, filePath, zoneId, globalCodes) {
    const content = fs.readFileSync(filePath, 'utf8');
    const tree = parser.parseFile(filePath, content);

    if (!tree) {
        reportError('failed to parse file', filePath, { row: 0, column: 0 });
        return '';
    }

    checkSyntaxErrors(tree, filePath);

    const out = [`// [START] SRC: ${filePath}\n`];

    for (const codeNode of tree.children) {
        if (codeNode.type !== 'code') continue;

        const idNode = codeNode.childForFieldName('id') || codeNode.children.find(c => c.type === 'id');
        if (!idNode) {
            reportError('expecting valid code id', filePath, codeNode.startPosition);
            continue;
        }

        const localId = parseInt(idNode.text, 10);
        if (Number.isNaN(localId) || localId > 99999) {
            reportError('code id must be smaller than 99999', filePath, idNode.startPosition);
        }

        const fullCode = zoneId * 100000 + localId;
        if (globalCodes.has(fullCode)) {
            reportError(`reused diagnostic code id (${fullCode})`, filePath, idNode.startPosition);
        }
        globalCodes.add(fullCode);

        out.push(`// Diagnostic code: ${fullCode}\n`);

        const funcNode = codeNode.children.find(c => c.type === 'function');
        const staticNode = codeNode.children.find(c => c.type === 'static');

        if ((!funcNode && !staticNode) || (funcNode && staticNode)) {
            reportError('expecting a valid function/static definition', filePath, codeNode.startPosition);
            continue;
        }

        if (staticNode) {
            out.push(emitStaticCode(fullCode, staticNode, filePath));
        } else {
            out.push(emitFunctionCode(fullCode, funcNode, filePath));
        }
    }

    out.push(`// [END] SRC: ${filePath}\n\n`);
    return out.join('');
}

function collectDiagFiles(dir, results = []) {
    let entries;
    try {
        entries = fs.readdirSync(dir, { withFileTypes: true });
    } catch {
        return results;
    }

    entries.sort((a, b) => a.name.localeCompare(b.name));

    for (const entry of entries) {
        if (entry.isDirectory()) {
            if (entry.name.startsWith('.') || entry.name === 'node_modules') continue;
            collectDiagFiles(path.join(dir, entry.name), results);
        } else if (entry.isFile() && entry.name.endsWith('.diag')) {
            results.push(path.join(dir, entry.name));
        }
    }

    return results;
}

function generateHeader(parser, scanDirs) {
    const chunks = [[
        '// GENERATED DIAGNOSTIC CODES RESOURCE!',
        '#pragma once',
        '#include <iostream>',
        '#include <string>',
        '#include <format>',
        '#if defined(_MSC_VER)',
        '    #define FORCE_INLINE __forceinline',
        '#elif defined(__GNUC__) || defined(__clang__)',
        '    #define FORCE_INLINE __attribute__((always_inline)) inline',
        '#else',
        '    #define FORCE_INLINE inline',
        '#endif',
        '',
        '',
    ].join('\n')];

    const globalCodes = new Set();

    for (const scanDir of scanDirs) {
        if (!fs.existsSync(scanDir) || !fs.statSync(scanDir).isDirectory()) {
            reportError(`Directory does not exist or is invalid: ${scanDir}`);
            process.exit(2);
        }

        console.log(`Scanning directory: ${scanDir}`);
        for (const diagFile of collectDiagFiles(scanDir)) {
            const zone = path.basename(diagFile, '.diag');
            if (!/^[0-9]+$/.test(zone)) {
                reportError(`All .diag file names must only contain digits! ('${zone}')`);
                process.exit(7);
            }

            console.log(`Processing file: ${diagFile}`);
            chunks.push(processDiagFile(parser, diagFile, parseInt(zone, 10), globalCodes));
        }
    }

    return chunks.join('');
}

function main() {
    console.log('Generating Diagnostic codes...');

    const args = process.argv.slice(2);
    if (args.length < 3) {
        reportError('Must pass at least three arguments! (outputDir, outputFilename, dir, ...)');
        process.exit(1);
    }

    const [outputDir, outputFilename, ...scanDirs] = args;
    if (!fs.existsSync(outputDir) || !fs.statSync(outputDir).isDirectory()) {
        reportError(`Directory does not exist or is invalid: ${outputDir}`);
        process.exit(2);
    }

    const parser = createParser(DIAG_DIR);
    const headerContent = generateHeader(parser, scanDirs);

    if (hasErrors) {
        process.exit(5);
    }

    const outputPath = path.join(outputDir, outputFilename);
    fs.writeFileSync(outputPath, headerContent, 'utf8');
    console.log(`Successfully saved to: ${outputPath}`);
}

main();
