---
title: 'Ignoreable identifiers'
summary: 'Prefix with `_`'
tags:
    - for-functions
---

Use the `_` character to

- ignore a return value: `_ = foo();`
- ignore a argument name `fun foo(int _, int _){...}`

### Proof of concept

In the proof of concept compiler a variable or parameter that is never used is a error. `_` can be used instead of a name:

```c
func on_click(x: int, _: int, _: string): bool { return x > 10; }

proc main()
{
    _ = on_click(1, 2, "left");
}
```

- `_` can be used for more than one parameter, and for the value in a `case Circle(_):`.
- `_` can't be read, and variables can't be declared with it. Write `_ = foo();` instead of `let _ = foo();`.
- The `[unused]` attribute from {{<link "Attributes.md">}} also works, and keeps the name.
- A return value can still be ignored without `_`.
