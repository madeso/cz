---
title: "Default values in structs"
summary: "`width: int = 800;`"
tags:
    - for-types
    - hash-keywords
---

A field that isn't in a struct literal gets a default value. Without one it is a error to not specify the field, so nothing is random or forgotten by accident:

```c
struct Settings
{
    title: string;              // has to be specified
    version: int = ...;         // the same
    width: int = 800;
    seed: int = #undefined;     // could be anything
}

let settings = Settings{title: "my game", version: 1};
```

- `= value` is used when the field isn't in the literal.
- `= ...` means that it is a error to not specify the field. Nothing at all is the same as `= ...`.
- `= #undefined` means that the field isn't initialized. The value is unknown until something is stored in it.

`#undefined` can also be used as a value, for a variable or for a field in a struct literal:

```c
let x: int = #undefined;
var size: Size = {width: 3, height: #undefined};
size = #undefined;
```

### Proof of concept

This works in the proof of concept compiler:

- It works for all structs: with and without a name, generic, declared in a function or in a union. With `#extend` and `...value` it is only the fields that still are missing that get their default values.
- A default value follows the same rules as a `const`, so it can use literals, other structs and `const`s, but not call functions. It can use private things in the file where the struct is, and doesn't depend on where it is used. `|>` can't be used.
- There is no hidden zero value. A field with a struct in it is also required, use `size: Size = {};` to get the default values of that struct.
- The only default value for a pointer is `null`, since a default value can't call `new`.
- What is known about the default values is used: after `let node = Node{};` the compiler knows that a pointer in it is `null`.
- `#undefined` has to be all of the value. It can't be a argument, be returned or be a part of a larger expression, and the type has to be known.
- `#undefined` can't be used if there could be a pointer or a function in the value. The compiler doesn't check that there is a real value before it is used. A string or a array is never random, but don't depend on what is in it.
- A `const` that uses a default value can only do that if everything the default value uses is declared before the `const`.

### See also

- {{<link "Implicit struct names.md">}}
- {{<link "Keywords may start with hash.md">}}
- {{<link "extend keyword.md">}}
