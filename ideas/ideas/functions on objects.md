---
title: 'Functions on objects'
summary: ' '
tags:
    - oop
---


This would support `dynarray.push(...)`.

### Proof of concept

In the proof of concept compiler a struct can have functions. It is syntax sugar for a function where the first argument is the struct:

```c
struct Foo
{
    x: i32;

    func twice(): i32 { return this.x * 2; }
    proc mut bar(x: i32) { this.x += x; }
}

proc main()
{
    var foo = Foo{x: 1};
    foo.bar(42);
}
```

- `foo` is a implicit argument, called `this` in the function. Fields and other functions in the struct always need `this.` before the name.
- `this` can only be changed if there is a `mut` before the name of the function. Only a `proc` can have it, and then `foo` needs to be a `var`.
- Unlike other `mut` arguments there is no `mut` in the call, it is `foo.bar(42)` and not `(mut foo).bar(42)`.
- The rules for arguments are the same as for other functions, so `foo` can't be used in the arguments if `this` is `mut`, unless it is copied.
- The functions can only be called with `foo.bar(42)`, not with `bar(mut foo, 42)`. Other functions can have the same name, but not fields or functions in the same struct or in one it extends.
- With `#extend` the functions in the extended struct can be used too, see {{<link "extend keyword.md">}}.
- The functions don't need to be imported. If the struct is exported then so are all of its functions.
- Variants declared in a union and structs without a name can't have functions.
- Functions implemented in C++ can also be in a struct, `this` is called `cz_this` in the C++ code.

### See also
* {{<link "Overloading and function oop syntax.md">}}
