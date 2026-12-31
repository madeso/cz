---
title: "Division operators"
summary: "`/` always returns a float, `./` is for ints"
tags:
    - for-functions
    - operators
---

In C the result of `a / b` depends on the types, and `1 / 2` is `0`. It's a common mistake when calculating something like a average or a percentage. With two operators the code says what is meant:

```c
let a = 7 / 2;      // 3.5
let b = 7 ./ 2;     // 3
```

### Proof of concept

This works in the proof of concept compiler:

```c
func average(sum: int, count: int): float { return sum / count; }

proc divide()
{
    var pages = 45 ./ 10;   // 4
    pages ./= 2;            // 2
    pages /= 2;             // error: a float can't be stored in a int
    let wrong = 4.5 ./ 2.0; // error: not ints
}
```

- `/` works for all numbers. For floats the result has the same type, and for ints it is a `float`, or a `f64` if that is what is needed: `let x: f64 = a / b;`. A `#fixed` is rounded, see {{<link "Types with a range.md">}}.
- `./` only works for ints, and the result has the same type. It is rounded towards zero, so `-7 ./ 2` is `-3`, and `%` is what is left.
- Both sides still need the same type, so `a / 1.5` is a error if `a` is a `int`.
- They have the same precedence as `*` and `%`.
- For ints `./` has to be used where the value has to be known while compiling, like in a enum or a macro, since only ints can be calculated there.
- `1 ./ 0` is a error if both values are known while compiling. `1 / 0` is infinity, like for other floats.

### See also

- {{<link "ideas/operators.md">}}
