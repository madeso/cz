---
title: 'Variables and control flow'
summary: '`let`, `var` and the built in types'
weight: 10
---

```c
const limit = 10; // known when compiling, and the only one allowed outside of functions

proc variables()
{
    let a = 1;          // can't change
    var b = 2;          // can change
    let c: i32 = 3;     // with a type
    b += a;
    print(string_from_int(b * limit) + string_from_i32(c));
    a = 2;              // error: a is a let
}
```

| Type | |
| --- | --- |
| `i32`, `i64` | integers, `int` is another name for `i64` |
| `f32`, `f64` | floating point numbers, `float` is another name for `f32` |
| `bool` | `true` or `false` |
| `string` | text, `+` joins two strings |

- A number in the code gets the type that is needed, so `let c: i32 = 3;` works. Without anything to go on `3` is a `int` and `3.0` is a `float`.
- Everything else needs a function from the `convert` module, like `i64_from_i32` or `string_from_int`.
- A variable always has a value.
- The operators are the ones from C: `+ - * / %`, `== != < <= > >=`, `&& || !` and `= += -= *= /= %=`. There is no `++`, and a assignment isn't a value.

A variable that isn't used is a error. Use `_` for things that you don't care about, or the `[unused]` attribute to keep the name:

```c
func on_click(x: int, _: int, [unused] button: string): bool { return x > 10; }

proc ignore()
{
    _ = on_click(1, 2, button: "left");
}
```

See {{<link "const vs var vs let.md">}} and {{<link "Ignorable identifier.md">}}.

## Control flow

```c
func count_down(start: int): int
{
    var steps = 0;
    var value = start;
    while(value > 0)
    {
        if(value % 2 == 0) value = value / 2;
        else value -= 1;
        steps += 1;
    }
    return steps;
}
```

The condition has to be a `bool`, so `if(value)` is a error for a number. There is also a `switch`, but only for unions, see {{<link "structs and unions.md">}}.

`for` is the same as in C, and `each` goes through everything in a array, a dictionary or a struct with `size` and `get`:

```c
from array import Array;

func sum_squares(count: int): int
{
    var ret = 0;
    for(var i = 0; i < count; i += 1)
    {
        ret += i * i;
    }
    return ret;
}

func sum(values: Array<int>): int
{
    var ret = 0;
    for(values each value) ret += value;
    return ret;
}
```

All parts of the first one are optional, so `for(;;)` loops until something leaves it. For more about `each`, see {{<link "arrays and dictionaries.md">}}.

`break` leaves the closest loop, and `continue` goes to the next value (after the last part of a `for`, if there is one):

```c
func first_power_of_two_above(limit: int): int
{
    var ret = 1;
    while(true)
    {
        if(ret > limit) break;
        ret *= 2;
    }
    return ret;
}

func sum_odd(count: int): int
{
    var ret = 0;
    for(var i = 0; i < count; i += 1)
    {
        if(i % 2 == 0) continue;
        ret += i;
    }
    return ret;
}

func outside()
{
    break; // error
}
```

Unlike in C, a `break` in a `switch` also leaves the loop, since a `case` never needs one.

Next: {{<link "functions and procedures.md">}}
