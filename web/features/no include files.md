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

This is similar to `export { Vector, add } from "./vector"` in typescript. It doesn't make the names usable in `geometry.cz`, that still needs a import.
