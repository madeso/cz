---
title: 'Help from the compiler'
summary: 'find functions, and run code with errors'
weight: 80
---

If you know what you have but not what the function is called, then write `.()` and the compiler lists the functions that match. With a name it also suggests a declaration if there is no such function:

```c
func area(width: int, height: int): int { return width * height; }

proc unnamed()
{
    let a: int = .(2, 3); // error: could be area(2, height: 3)
    print(string_from_int(a));
}
```

See {{<link "Unnamed functions to be autocompleted.md">}}.

A program can also be compiled even if it has errors, with `--allow-errors non-syntax` or `--allow-errors all`. It works until it reaches the code with the error, and then it stops and prints what the error was. This is useful in the middle of a large change. See {{<link "Can build functions that has compile errors.md">}}.

Names that start with `#` are reserved for keywords, so new ones can be added without breaking any code. See {{<link "Keywords may start with hash.md">}}.

## In a editor

The folder `editor/vscode` has a extension for Visual Studio Code. It uses `cz_language_server`, that is built together with the compiler and works with other editors too. It has autocomplete, documentation, navigation, rename and quick fixes for many of the errors, for example to import something or to add missing cases.

It knows about things that are special for CZ:

- After a `|>` the first argument isn't included, since that is the value from the pipeline.
- The functions that match a `.()` are quick fixes, and so is the suggested declaration.
- *Extract to a function* makes a `func` if that is possible and otherwise a `proc`, and adds `mut` to what is changed.
- A rename also changes the names of arguments in calls, and functions that follow a trait.

A refactoring is only suggested if the code after it has no new errors.

Back to the {{<link "introduction for programmers/_index.md">}}
