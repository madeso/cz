// Checks the colors of the code, without a editor

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const oniguruma = require('vscode-oniguruma');
const textmate = require('vscode-textmate');

const root = path.join(__dirname, '..');

/** Each is some code, and a part of it with the scope that it should have */
const expected = [
    ['func add(a: int): int { return a + 1; }', 'func', 'storage.type.function.cz'],
    ['func add(a: int): int { return a + 1; }', 'add', 'entity.name.function.cz'],
    ['func add(a: int): int { return a + 1; }', 'int', 'support.type.primitive.cz'],
    ['proc mut grow() {}', 'grow', 'entity.name.function.cz'],
    ['struct #array List<T> {}', 'List', 'entity.name.type.cz'],
    ['enum union Shape { Dot {} }', 'Shape', 'entity.name.type.cz'],
    ['from io import print;', 'io', 'entity.name.namespace.cz'],
    ['from player/utils import clamp;', 'player/utils', 'entity.name.namespace.cz'],
    ['from player/utils import clamp;', 'import', 'keyword.control.import.cz'],
    ['from "../utils" import clamp;', 'import', 'keyword.control.import.cz'],
    ['type Price = int #fixed 0.01 #range 0...50.25;', '#range', 'keyword.other.cz'],
    ['type Price = int #fixed 0.01 #range 0...50.25;', '50.25', 'constant.numeric.cz'],
    ['const a = #embed "a.txt";', '#embed', 'keyword.other.cz'],
    ['export #overload func area { area_of_box };', '#overload', 'keyword.other.cz'],
    ['export #overload func area { area_of_box };', 'area', 'entity.name.function.cz'],
    ['from io import #all : console;', '#all', 'keyword.control.cz'],
    ['console.@repeat(3) {}', '@repeat', 'entity.name.function.macro.cz'],
    ['let x = 1.5;', '1.5', 'constant.numeric.cz'],
    ['let x = "a\\n";', '\\n', 'constant.character.escape.cz'],
    ['let x = r"a\\n";', 'a\\n', 'string.quoted.double.cz'],
    ['let x = f"a {name} b";', 'name', 'meta.embedded.expression.cz'],
    ['let x = f"a {{name}} b";', 'name', 'string.quoted.double.cz'],
    ['let x = f"{value:>8}"; let y = 2;', 'let y', undefined, 'string.quoted.double.cz'],
    ["let x = '''a\nb''' + c;", 'b', 'string.quoted.triple.cz'],
    ["let x = '''a\nb''' + call();", 'call', 'entity.name.function.cz'],
    ['@repeat(3) {}', '@repeat', 'entity.name.function.macro.cz'],
    ['#define @repeat(x: Expression<int>): Body {}', '@repeat', 'entity.name.function.macro.cz'],
    ['let x = a ./ b;', './', 'keyword.operator.cz'],
    ['a ./= b;', './=', 'keyword.operator.cz'],
    ['#assert a;', '#assert', 'keyword.control.cz'],
    ['#test "a" { #check_false a; }', '#test', 'keyword.control.cz'],
    ['#test "a" { #check_false a; }', '#check_false', 'keyword.control.cz'],
    ['#test "a" [slow] { #section "b" { } }', '#section', 'keyword.control.cz'],
    ['// func', 'func', 'comment.line.double-slash.cz'],
    ['/* a\nfunc */', 'func', 'comment.block.cz'],
    ['#doc { if this is { text } #param a the a } func f() {}', 'if', 'comment.block.documentation.cz'],
    ['#doc { if this is { text } #param a the a } func f() {}', '#param', 'keyword.other.documentation.cz'],
    ['#doc { if this is { text } #param a the a } func f() {}', 'func', 'storage.type.function.cz'],
    ['#doc\n{\n  A.\n  #example title\n  {\n    let x = 1;\n  }\n  more\n}\nlet y = 1;', 'let', 'storage.type.cz'],
    ['#doc\n{\n  A.\n  #example title\n  {\n    let x = 1;\n  }\n  more\n}\nlet y = 1;', 'more', 'comment.block.documentation.cz'],
    ['[unused] let x = 1;', 'unused', 'entity.other.attribute-name.cz']
];

function tokenize(grammar, code) {
    const ret = [];
    let stack = textmate.INITIAL;
    for (const line of code.split('\n')) {
        const result = grammar.tokenizeLine(line, stack);
        stack = result.ruleStack;
        for (const x of result.tokens) { ret.push({ text: line.substring(x.startIndex, x.endIndex), scopes: x.scopes }); }
    }
    return ret;
}

async function main() {
    const wasm = fs.readFileSync(require.resolve('vscode-oniguruma/release/onig.wasm')).buffer;
    await oniguruma.loadWASM(wasm);
    const registry = new textmate.Registry({
        onigLib: Promise.resolve({ createOnigScanner: x => new oniguruma.OnigScanner(x), createOnigString: x => new oniguruma.OnigString(x) }),
        loadGrammar: async () => textmate.parseRawGrammar(fs.readFileSync(path.join(root, 'syntaxes/cz.tmLanguage.json'), 'utf8'), 'cz.json')
    });
    const grammar = await registry.loadGrammar('source.cz');

    for (const [code, part, scope, missing] of expected) {
        const tokens = tokenize(grammar, code);
        const found = tokens.find(x => x.text.trim() === part) ?? tokens.find(x => x.text.includes(part.split(' ')[0]));
        assert(found, `'${part}' isn't in ${code}`);
        if (scope) { assert(found.scopes.includes(scope), `'${part}' is ${found.scopes} and not ${scope} in ${code}`); }
        if (missing) { assert(tokens.filter(x => x.text.includes('let')).every(x => x.scopes.includes(missing) === false), `'${part}' is ${missing} in ${code}`); }
    }

    // nothing is open at the end of a file, so no string or comment ends in the wrong place
    const samples = path.join(root, '../../samples');
    const std = path.join(root, '../../compiler/std');
    const files = fs.readdirSync(samples, { recursive: true }).filter(x => /[\\/].*\.cz$/.test(x)).map(x => path.join(samples, x))
        .concat(fs.readdirSync(std).map(x => path.join(std, x)));
    for (const file of files) {
        const tokens = tokenize(grammar, fs.readFileSync(file, 'utf8').replace(/\r/g, '') + '\nlet end_of_file = 1;');
        const last = tokens.find(x => x.text === 'end_of_file');
        assert.deepStrictEqual(last?.scopes, ['source.cz', 'variable.other.cz'], file);
    }
    console.log(`grammar: ${expected.length} checks and ${files.length} files are ok`);
}

main().catch(error => { console.error(error.message); process.exit(1); });
