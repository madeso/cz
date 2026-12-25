---
title: "Sections inside a function"
summary: "Similar to local functions but with less typing"
tags:
  - for-functions
---

Works like a function but not named and immidiatly "called". the `with` explains what is "returned" back from the function out to the "calling" scope.

```c
func foo(x: i32, y: i32)
{
    var a := x+y;
    use (mut x, mut y) {
        // only use x and y, outer variables aren't touched (or read)
        // if no prefix, the var is to be considered unmutable (const/let)
        // mut means it is mutable (although we can't technically mutate arguments so that is an error)
        x += 3;
        y += x;
        if(x == 3) {
            return 0; // this returns from foo
        }
        let c = x + 1;
    }
    with (
        // theese are the variables that are exported from the use block to the calling scope
        export b = x+y;
        export c = ...; // syntax sugar for export c = c;
    );

    return a + b + c;
}
```

### Why?

Compared to a location function, the local variables comes first and the return values exposed from the function comes after the block. Both code and data follows the logical top to bottom flow.

### Design note

should we allow early returns?

### Proof of concept

This works in the proof of concept compiler:

```c
func foo(x: int, y: int): int
{
    var a = x + y;
    use (x, mut a) {
        a += x;
        if(a == 3) return 0; // returns from foo
        let c = a * 2;
    }
    with (
        export b = a + x;
        export c = ...;
    );
    return a + b + c + y;
}
```

- All variables from the function need to be listed, also constants and arguments. Things outside of the function, like other functions, can always be used.
- `mut` is only allowed if the variable can be modified outside of the section too.
- `with` can use the variables in the section. The exported variables work like `let`, and can have a type: `export b: int = 1;`.
- `with` can be skipped if there is nothing to export.
- A variable in the section can't have the same name as one outside of it, even if it isn't listed.
- A section has to be directly in a block, `if(a) use (b) {}` needs `{}` around the section.
- A listed variable that isn't used in the section gives a warning, unless it has the `[unused]` attribute.
