---
title: 'Traits'
summary: '`func sum<A: ArrayLike<int>>(values: A)`'
tags:
    - for-types
    - for-functions
    - from-rust
---

A trait is a list of functions. It is used to say what a type needs to have before it can be used in something generic:

```c
trait ArrayLike<T>
{
    func size(): int;
    func get(index: int): T;
}

func last<A: ArrayLike<T>, T>(values: A): T
{
    return values.get(values.size() - 1);
}
```

Without the trait the error is somewhere inside of `last`, that could be written by someone else. With it, the error is about the call and says what is missing:

```
Can't pass 'a' to 'last', since AStruct doesn't satisfy ArrayLike<T>
note: there is no func 'size()'
note: 'get(_:)' needs to have i64 as the type of 'index', but it is string
```

A struct has the trait if it has the functions, there is nothing to declare. This is checked at each call. A struct can also say what traits it follows, and then it is checked once, where the struct is:

```c
struct Range: ArrayLike<int>, Printable
{
    ...
}
```

### Proof of concept

All of this works in the proof of concept compiler:

- The functions need to have the same names, argument names and types, and the same `mut` and `move`. A `proc` in the trait can be a `func` in the struct, but not the other way around. The functions can also be `static`.
- `Self` is the type that has the trait, as in `func copied(): Self;`.
- A function in a trait that returns `#auto` can return anything, but it has to return something. Generic code can't know more about it, so what it does with the value is checked for each type.
- `T: A + B` needs both traits.
- The types in a trait are also used to find out what the other types are. In `last(Array ["a"])` it is `get` that says that `T` is `string`.
- Unlike the rest of the {{<link "generic types.md">}}, code that uses a type parameter with a trait is checked even if nothing calls it, and it can only use the functions in the traits. A type parameter without a trait can still be used for anything, and is checked for each type.
- `for(values each value)` works for everything with a `size` and a `get`, so also when `A` is `ArrayLike<T>`.
- What the types own is still only checked for each type, so copying a `T` is fine until something calls it with a type that owns something.
- Only structs have functions, so `int`, `string`, unions and pointers only have the traits without any functions.
- The compiler never looks for a trait when it decides what a call does, and there is nothing for them in the generated C++.

Things that don't exist:

- Fields, operators, state hints and default implementations in a trait, and traits that need other traits.
- Something like `impl` in rust, to give a trait to a type from someone else.
- A type that could be anything with a trait, like `dyn` in rust. That is a `interface`, which also can be used as a trait. See {{<link "Support both open and closed enum structures.md">}}.

### See also
* {{<link "generic types.md">}}
* {{<link "functions on objects.md">}}
