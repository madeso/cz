---
title: 'Strong typedefs'
summary: 'Like ada'
tags:
    - from-ada
    - for-types
---
Sample syntax:

Strong type def:

```
type MyInt = int;

proc test_strong() {
    var a : MyInt = 42;
    var b = 10;
    let c = a; // c is typed as a MyInt

    a = b; // error: can't assign int to MyInt
    b = a; // error can't assign MyInt to int

    a = b #as MyInt; // ok, cast to MyInt
    b = a #as int; // ok, cast to int
    b = a #as #base; // ok, sugar for casting to int
}
```

Weak typedef:
```
alias MyInt = int;

proc test_strong() {
    var a : MyInt = 42;
    var b = 10;
    let c = a; // c is typed as a MyInt

    a = b; // ok
    b = a; // ok
}
```

### Proof of concept

Both examples work in the proof of concept compiler:

- Literals can be used as a strong type, but a variable needs `#as`.
- Operators work like they do for the base type, and the result is the strong type. Both sides need to have the same type: `a + 1` works but `a + b` doesn't.
- `#as` only changes the type and never the value, so it can't convert a `f32` to a `int`. It works between all types that are declared from the same type.
- `#base` is what the type was declared as. With `type A = int; type B = A;` the base of `B` is `A`.
- `#as` is done before `*` and `+` but after `-`, so `-a #as int + 1` is the same as `((-a) #as int) + 1`.
- Conditions need a real `bool`, so a strong `bool` needs `#as bool`.
- All types can be used, also `type Point = struct { x: int; y: int; };`, and both `type` and `alias` can be inside of functions.
- A variant of a union can be used as a strong version of the union without `#as`.
- `type` and `alias` can't be used as a variant in a union, use the name of the struct.
