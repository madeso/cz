---
title: 'Embed data'
summary: 'using the `#embed` keyword'
tags:
    - hash-keywords
    - keywords
---

Add data files to app. The content of the file is a part of the program, so the file isn't needed when it runs.

```c
const data = #embed "some-file.txt";             // a string
const icon: Array<u8> = #embed "data/icon.png";  // the bytes
```

The path is relative to the file with the code. It has the same rules as the path in a import: use `/`, and `../` for the parent folder. It is a error if there is no such file.

### Is it binary or could it be strings too?

Both, and what it is used as decides which one it is:

- It is a `string` if nothing else is needed.
- It is the bytes if a array of `u8` is needed. That is the `Array<u8>` in the standard library, or any other `#array` with `u8` values.

It works everywhere a value does, like in a `const`, a argument or the default value of a field. If a `#overload` can be used with both, then it is a string.

### Character encoding and line endings

A string needs to have the same value on all computers, and be the same as if the text was written in the code:

- The file has to be in UTF-8, anything else is a error while compiling. A file in another encoding can still be used as bytes.
- A byte order mark at the start isn't a part of the string.
- `\r\n` is always a `\n`, the same as in a string with several lines. Git might change the line endings in a text file, and that shouldn't change what the program does.

The bytes are exactly what is in the file, nothing is changed.

### When the file changes

`cz_add_executable` and `cz_add_library` compile everything again when a embedded file is changed. The files don't have to be mentioned in CMake. The compiler writes a list of them with `--depfile`, that other build systems can use too. Ninja 1.8 is too old for this, 1.12 works.

A file that only is used in a `#test` isn't a part of the program, only of the one that runs the tests.

### Not decided

- Is there a need for the files in a whole folder, like `#embed "images/*.png"`?
- Each use makes a new copy of the content. A `const` only does that once, so that is the best way to use a large file.

### See also
* {{<link "Keywords may start with hash.md">}}
* {{<link "built in types.md">}}
* {{<link "Function overloads.md">}}
* {{<link "const vs var vs let.md">}}
