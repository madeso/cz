---
title: 'Import statement'
summary: 'No include files'
tags:
    - from-typescript
---

- It should work kinda like typescript modules
- Parse C headers to modules
- Modules may accept arguments? (single style headers with define arguments?)

Task: Learn more about typescprip imports.

### Proof of concept

The proof of concept compiler can import names from other files. Everything is private to the file unless it is marked with `export`.

```c
// vector.cz
export struct Vector { x: int; y: int; }
export func add(a: Vector, b: Vector): Vector { return Vector{x: a.x + b.x, y: a.y + b.y}; }
```

A import is also private to the file, use `export` instead of `import` to pass the names on to other modules.

```c
// geometry.cz
from vector export Vector, add;

// main.cz
from geometry import Vector, add;
```

The name is a path that is relative to the file: `from player/utils import clamp;`. It can also be written as a string, `from "./player/utils" import clamp;` (or `"./player/utils.cz"`), and that is the only way to get to a parent folder. Without the string it could also be something in a library or in the standard library.

Files with the same path can be used together. The name of the library is a part of the module, and it can be written first in the import: `from std/array import Array;` and `from shapes/math/circle import area;`.

### Everything and other names

```
from vector import #all;             // everything that is exported, used directly
from vector import #all : v;         // the same but as v.Vector and v.add
from vector import add : add_vector; // only add, but it is called add_vector here
```

- With a `:` only the new name is available. `v` can't be used for anything else in the file, except for fields and argument names.
- `#all` is alone in the import, so another import is needed for names from the same module.
- Something that is declared in the file or imported by name is used before a name from `#all`. The same name in two `#all` is only a error if it is used, so a library can add a name without breaking the programs that use it. Variables can have the same name too.
- All of it can be exported, `from vector export #all;`, except for `#all : v`.

This is similar to `export { Vector, add } from "./vector"` in typescript. It doesn't make the names usable in `geometry.cz`, that still needs a import.
