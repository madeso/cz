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
- `#as` only changes the type and never the value, so it can't convert a `f32` to a `int`. It works between all types that are declared from the same type. The exception is a `#fixed`, where `#as int` removes the decimals.
- `#base` is what the type was declared as. With `type A = int; type B = A;` the base of `B` is `A`.
- `#as` is done before `*` and `+` but after `-`, so `-a #as int + 1` is the same as `((-a) #as int) + 1`.
- Conditions need a real `bool`, so a strong `bool` needs `#as bool`.
- All types can be used, also `type Point = struct { x: int; y: int; };`, and both `type` and `alias` can be inside of functions.
- A variant of a union can be used as a strong version of the union without `#as`.
- `type` and `alias` can't be used as a variant in a union, use the name of the struct.

They can also be generic:

```c
alias List<T> = Array<T>;
alias IntMap<T> = Dictionary<int, T>;
type Id<T> = int;

struct Ship { id: Id<Ship>; }
struct Dock { id: Id<Dock>; }
```

- `List<int>` is the same type as `Array<int>`, but a `Id<Ship>` can't be used as a `Id<Dock>` without `#as`. The type parameter doesn't have to be used.
- The types can be left out in the same places as for other {{<link "generic types.md">}}: `List [1, 2]`, `IntMap {(1: "a")}` and when calling a function with a `List<T>`. The exception is a static function, where `Twice.make(1, 2)` needs to be `Twice<int>.make(1, 2)`, unless the alias has exactly the same type parameters as the type.
- The type parameters can have {{<link "traits.md">}}.
- Like other generic types they can't be declared in functions, and they are only checked for the types they are used with.

### See also
* {{<link "Types with a range.md">}}
