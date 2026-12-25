---
title: "Sections inside a function"
summary: "Similar to local functions but with less typing"
tags:
  - for-functions
---

Works like a function but not named and immidiatly "called"

```c
func foo(x: i32, y: i32)
{
    var a := x+y;
    use (x, y) {
        // only use x and y, outer variables aren't touched (or read)
        // if no prefix, the var is to be considered unmutable (const/let)
        // 
        x += 3;
        y += x;
        const c = x + 1;
    }
    with (
        const b = x+y;
        const c = ...; // if name match
    );

    return a + b + c;
}
```

### Why?

Compared to a location function, the local variables comes first and the return values exposed from the function comes after the block. Both code and data follows the logical top to bottom flow.

### Design note

should we allow early returns?
