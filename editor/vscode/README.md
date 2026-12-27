# CZ for Visual Studio Code

Support for the [CZ programming language](https://github.com/madeso/cz):

- errors and warnings while writing, with notes and quick fixes
- autocomplete for variables, fields, functions, types, enum values, argument names and keywords. Things that aren't imported yet are included, and the import is added
- information about names, the arguments of a call, and the types of variables
- go to declaration, type and implementations, find all references, and symbols in a file or the workspace
- rename in all files. It is refused if it would lead to new errors
- refactoring: extract a variable or function, inline a variable, write the type, add documentation and organize imports
- colors, also in markdown, folding and selections

There is no formatter, since there is no decided code style for CZ yet.

## Getting started

The extension needs `cz_language_server`, that is built together with the compiler:

```
cmake -S . -B build
cmake --build build --config Release --target cz_language_server
```

If it is built somewhere in the folder that is open then it is found automatically, and that includes projects that have CZ as a submodule. The newest one is used, and it is only started if you trust the folder. Otherwise set `cz.server.path`. After building a new version, click on `CZ` in the status bar to restart it.

| Setting | |
| --- | --- |
| `cz.server.path` | the path to `cz_language_server` |
| `cz.standardLibrary` | the folder with the standard library, if it isn't the one next to the source code of the server |
| `cz.trace.server` | log the messages between the editor and the server |

The types that are shown after variables are inlay hints, use `editor.inlayHints.enabled` to turn them off.

## Install

Run this in `editor/vscode`:

```
npm install
npm run package
code --install-extension cz-0.1.0.vsix
```

## Working on the extension

Almost everything is in the language server, see `compiler/src/cz/language_server.h`. Open `editor/vscode` in Visual Studio Code and press F5 to start another editor with the extension.

`npm test` checks the colors, and then runs the extension in a real editor with the server that was built last. It downloads the editor, unless `CZ_TEST_VSCODE` is the path to one. `CZ_TEST_SERVER` selects another server.

Other editors with support for the language server protocol can use `cz_language_server` too. It uses stdin and stdout.
