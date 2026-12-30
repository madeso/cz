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
| `i8`, `i16`, `i32`, `i64` | integers, `int` is another name for `i64` |
| `u8`, `u16`, `u32`, `u64` | unsigned integers, they are never negative, `uint` is another name for `u64` |
| `f32`, `f64` | floating point numbers, `float` is another name for `f32` |
| `bool` | `true` or `false` |
| `string` | text, `+` joins two strings |

- A number in the code gets the type that is needed, so `let c: i32 = 3;` works. Without anything to go on `3` is a `int` and `3.0` is a `float`.
- Everything else needs a function from the `convert` module, like `i64_from_i32` or `string_from_int`.
- A unsigned number that gets too large (or less than 0) starts over from the other end, so a `u8` with 255 is 0 after `+= 1`. `-x` is a error for unsigned types.
- If everything is known while compiling, then a result that doesn't fit is a error. `let c: u8 = 200 + 100;` is one of those.
- A variable always has a value. With `let a: int = #undefined;` it is unknown what it is, see {{<link "Default values in structs.md">}}.
- The operators are the ones from C: `+ - * / ./ %`, `== != < <= > >=`, `&& || !` and `= += -= *= /= ./= %=`. There is no `++`, and a assignment isn't a value.
- `/` always returns a floating point number, also for ints, so `7 / 2` is `3.5`. `./` is for dividing ints: `7 ./ 2` is `3`. See {{<link "Division operators.md">}}.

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
        if(value % 2 == 0) value ./= 2;
        else value -= 1;
        steps += 1;
    }
    return steps;
}
```

The condition has to be a `bool`, so `if(value)` is a error for a number. 

A `switch` works for `int`, `string`, `bool`, enums and unions. The value of a `case` has to be known while compiling:

```c
func describe(x: int): string
{
    var ret = "";
    switch(x)
    {
        case 0:
            return "nothing";
        case 1:
        case 2:
            ret = "a few";
            break;
        #case $ > 100 && $ < 200:
            ret = "many";
            break;
        default:
            ret = "something else";
            break;
    }
    return ret;
}

func missing_break(x: int): int
{
    var ret = 0;
    switch(x)
    {
        case 1: // error
            ret = 1;
        default:
            ret = 2;
            break;
    }
    return ret;
}
```

- A case with code has to end with `break`, `return` or `continue`. Only a case without any code continues in the next one.
- `#case` has a condition, where `$` is the value in the `switch`. The first case that matches is used. With `#case` any type works, like a `float`.
- A `default` is needed if there could be other values, and it has to be last.

In the `default`, `#values` is a array with the values of all cases. It can't be used together with `#case`:

```c
from array import Array;
from io import print;

proc parse(text: string): bool
{
    switch(text)
    {
        case "yes":
        case "y": return true;
        case "no": return false;
        default:
            const values = Array<string> #values;
            print("Expected one of:");
            for(values each value) print(" " + value);
            return false;
    }
}
```

See {{<link "structs and unions.md">}} for how it works with enums and unions.

There is also a `switch` that is a value. It is written after what it looks at, with `=>` instead of `:` and a `,` between the cases:

```c
enum Direction { Up, Right, Down, Left }
enum Orientation { North, East, South, West }

func describe(x: int): string
{
    return x switch
    {
        case 0 => "nothing",
        case 1 => case 2 => "a few",
        #case $ > 100 && $ < 200 => "many",
        default => "something else",
    };
}

func is_vertical(direction: Direction): bool
{
    let orientation = direction switch : Orientation
    {
        case .Up    =>
        case .Right => .East,
        case .Down  => .South,
        default => return false,
    };
    return orientation == .South;
}

func missing_default(x: int): int
{
    return x switch { case 1 => 2 }; // error
}

func return_in_the_middle(x: int): int
{
    return 1 + (x switch { case 1 => return 0, default => 2 }); // error
}
```

- The type after `switch` is optional. Without it the type is what is needed there, like the type of the variable, and otherwise the type of the first value.
- `return` leaves the function instead of having a value. That only works when the `switch` is all of the value for a variable, assignment or `return`.
- It is before `*`, `/` and `+`, so `a + b switch { ... }` is `a + (b switch { ... })`.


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

`break` leaves the closest loop or `switch`, and `continue` goes to the next value in the closest loop (after the last part of a `for`, if there is one):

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

Next: {{<link "functions and procedures.md">}}
