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
    case Float(value):
        // or name the value
        print(string_from_float(value.f));
    // compile error: AnotherFloat not matched...
}
```

A variant is either the name of a existing struct, or a struct that is declared inside the union. Both can be used in the same union. A struct declared in the union is named via the union:

```c
let a: Var = Int{i: 42};
let b: Var = Var.AnotherFloat{f: 4.2};
```

The value only needs a name if the switch isn't on a variable and the value is used.

Cases don't fall through so they don't need a `break`. If the `switch` is in a loop then `break` leaves the loop.

The proof of concept compiler supports closed enums.

### Open enum

A open enum would be more a classical interface and virutal functions with inheritence. This is to support adding additional "types" to something that is published.
