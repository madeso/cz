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

#### Static functions

With `static` before `func` or `proc` the function isn't called on a value, so it has no `this`. It is useful for functions that create something:

```c
struct Point
{
    x: int;
    y: int;

    static func origin(): Point { return Point{x: 0, y: 0}; }
    static func make(x: int, y: int): Point { return Point{x: x, y: y}; }
}

struct Box<T>
{
    value: T;
    static func of(value: T): Box<T> { return Box<T>{value: value}; }
}

let a = Point.origin();
let b = Point.make(1, y: 2);
let c = Box.of(3); // the same as Box<int>.of(3)
```

- The name of the struct is always needed, also in the other functions in the same struct.
- They are called on the type and never on a value, `a.origin()` is a error.
- The type arguments are only needed if they can't be found from the arguments, or from how the result is used. `let b: Box<i32> = Box.of(3);` is a `Box<i32>`. This works like the types in generic functions, see {{<link "generic types.md">}}.
- They aren't a part of structs that `#extend` this one, so `Circle #extend Point` can have its own `make`.
- In a generic function `T.make()` works if the type that is used has a static function named `make`.
- A static function can't have the same name and argument names as another function in the struct, or the same name as a field.
- `static` is a keyword, so it can't be used as a name.
- Only structs can have them, not unions. There are no static variables, use a `const` outside of the struct.

### See also
* {{<link "Overloading and function oop syntax.md">}}
