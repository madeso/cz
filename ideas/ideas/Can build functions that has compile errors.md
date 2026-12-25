---
title: 'build and run code with compile errors'
summary: 'Good for testing ideas halfway through implementation'
tags:
    - build
---

They will assert/crash at runtime with an error but this might be desirable if you know during a refactor that some part of the code is never touched but you want to test the assumption that the refactor fixed a bug/improved perf.

### Proof of concept

The proof of concept compiler has the option `--allow-errors`:

- `none`: any error stops the build, this is the default.
- `non-syntax`: errors are allowed if everything can be parsed. For example wrong types, unknown names or missing modules.
- `all`: syntax errors are also allowed. The compiler guesses where the broken code ends, so more code than expected could be affected.

The errors are still shown, but as warnings. When the program is running it stops if it reaches a statement with a error:

```c
func area(size: Size): int
{
    if(size.width == 0) return 0; // works
    return size.widht * 2;
}
// Stopped at code with a compile error:
// main.cz:4:17: There is no field named 'widht' in Size
```

- Only the innermost statement is replaced. A error in the condition of a `if` affects all of it, but a error in one of the branches doesn't affect the other.
- A function with a error in its parameters or return type stops when it is called.
- Constants and types with errors are fine until something uses them.
