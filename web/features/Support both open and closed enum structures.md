---
title: "Open and closed enum structures"
summary: "Rust enums vs a oop interface"
tags:
  - oop
  - from-rust
---

### Closed enum

Closed enum structures would be encompass both classical enums and rust enums/unions. "Pattern matching"/matching on type here would be great.

```c
struct Int { i: int; }
struct Float { f: float; }

enum union Var
{
    Int, Float, AnotherFloat { f: float }
}

let v: Var = ...;
switch(v) {
    case Int:
        // v is a Int in here
        print(string_from_int(v.i));
        break;
    case Float(value):
        // or name the value
        print(string_from_float(value.f));
        break;
    // compile error: AnotherFloat not matched...
}
```

A variant is either the name of a existing struct, or a struct that is declared inside the union. Both can be used in the same union. A struct declared in the union is named via the union:

```c
let a: Var = Int{i: 42};
let b: Var = Var.AnotherFloat{f: 4.2};
```

The value only needs a name if the switch isn't on a variable and the value is used.

A case has to end with a `break`, unless it always returns or continues the loop that it is in. Just like in C#, only a case without any code continues in the next one. `break` leaves the `switch`, and not the loop around it.

```c
switch(v) {
    case Int:
    case Float:
        print("a number");  // could be both, so v is still a Var
        break;
    default:
        print("something else");
        break;
}
```

The proof of concept compiler supports closed enums, both `enum union` and the classical ones. See {{<link "bitset.md">}} for the last kind.

### Switch on other things

`switch` also works for enums, `bool`, `int` and `string`. The values have to be known while compiling, and the same value can't be used twice.

`#case` is for everything else. It has a condition where `$` is the value in the `switch`, and it can be mixed with regular cases. The first one that matches is used:

```c
func describe(x: int): string
{
    switch(x)
    {
        case 0: return "nothing";
        case 1 + 1:
        case 3: return "a few";
        #case $ > 100 && $ < 200: return "many";
        #case is_even($): return "even";
        default: return "odd";
    }
}
```

- There has to be a case for each value in a enum, `enum union` or `bool`, or a `default`. All others need a `default`, and so does everything with a `#case`.
- A combination of bits doesn't have a name, so a bitset needs a `default` too.
- `default` has to be last.
- With `#case` any type can be used, like `float` or a struct.
- `$` is a copy, so a value that owns something can't be used with `#case`.

In `default`, `#values` is a array with all values that have a `case`, in the same order. It has the same type as the value in the `switch`:

```c
proc parse(text: string): bool
{
    switch(text)
    {
        case "yes": return true;
        case "no": return false;
        default:
            const values = Array<string> #values;
            print("Expected one of:");
            for(values each value) { print(" " + value); }
            return false;
    }
}
```

`#values` can't be used if there is a `#case`, since that could be any number of values, or with a `enum union`, since the cases aren't values.

The generated C++ is a `switch` when C++ allows it. For strings, `bool` and when there is a `#case`, the value is stored in a variable that is used in a `if`/`else`.

### Switch expression

A `switch` can also be a value, like in C#. Then it is after what it looks at, and each case has a value after `=>`:

```c
let orientation = direction switch : Orientation
{
    case .Up    =>
    case .Right => .East,
    case .Down  => .South,
    case .Left  => .West,
    default => return false,
};
```

It works in the same way as the statement, so `#case`, `$`, `#values`, naming the value of a variant and several cases with the same value can all be used. The differences are:

- Between the cases there is a `,`, and one after the last case is allowed.
- `: type` is optional. Without it all values need to have the type that is needed where the `switch` is, or the same type as the first one if that isn't known.
- A case can have a `return`, with or without a value, that leaves the function. Something before the `switch` could already be evaluated then, so it is only allowed when the `switch` is all of the value for a variable, assignment, `return` or another case.
- `switch` is evaluated after `#as` and before `*`, so `a + b switch { ... }` is `a + (b switch { ... })`.
- In a f-string there has to be `()` around it if it has a type, since a `:` is where the format starts.
- It can't be used in a `const`.

In the generated C++ it is a lambda that is called directly. If there is a `return` then it is a regular `switch` (or `if`/`else`) before the statement, that stores the value in a `std::optional`.

### Open enum

A open enum would be more a classical interface and virutal functions with inheritence. This is to support adding additional "types" to something that is published.
