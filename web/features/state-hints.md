---
title: "State hints"
summary: "Instead of custom logic for certain types, have editor types instead"
tags:
    - editor
    - for-types
---

```c
// sample optional implementation with kotlin like editor hints
struct Optional<T>
{
    union struct {
        None: {}, Value {value: T}
    } data;
    // union of typesafe anonomous structs

    #imply_var {has: bool => .data == .Value;}
    // there is a variable, when it is true .data has to have a value

    func has_value(): bool
    #imply_result(return == true => has==true)
    // if the return value is true, the has property has to be true
    {
        return data == .Value;
    }

    func get(): T
    #imply_require(has == true)
    // this function can only be called if has is true
    {
        // if has is true, the declartion of has implies that data is Value and we can access value safely
        return data.value;
    }
};
```

### Proof of concept

The proof of concept compiler checks the hints, so forgetting to check a optional is a error and not only something in the editor. The example needs some changes to work with the current syntax:

```c
struct Optional<T>
{
    data: enum union { None {}, Value { value: T } };

    #imply_var {has: bool => .data == .Value;}

    func has_value(): bool
    #imply_result(return == true => has == true)
    {
        return this.data == .Value;
    }

    func get(): T
    #imply_require(has == true)
    {
        return this.data.value;
    }
}

proc example(a: Optional<int>)
{
    a.get(); // error: 'get' can only be called when it is known that has == true
    if(a.has_value()) { a.get(); } // ok
    if(a.has_value() == false) { return; }
    a.get(); // ok
}
```

- The compiler keeps track of what is known about unions and bools in variables and their fields, through `if`, `while`, `switch`, `return`, `!`, `&&` and `||`. It forgets what it knows when the variable is changed.
- This also works without hints. A union can be compared with `== .Variant`, and when the variant is known its fields can be used directly.
- `has` is another name for the condition and not a real variable, so it can only be used in hints. This means that `has == false` is the same as `.data != .Value`.
- The hints on a function are between the return type and the body, and there can be more than one.
- Conditions can be combined with `&&`, and `has == true` can be written as `has`. They can use parameters too: `func f(a: Optional<int>): int #imply_require(a.has)`.
- Pointers can be compared with `null`, and in `#imply_after` what is returned is called `return`: `#imply_after(return != null)`. See {{<link "Helpful memory management.md">}}.
- `#imply_result` is only for functions that return `bool`. Every `return` is checked, so a function can't promise something that isn't true. Functions implemented in C++ are trusted.
- A result that is stored in a variable is forgotten: `let has = a.has_value(); if(has) { a.get(); }` is a error.

`#imply_after` is for functions that change something, it is always true after the call:

```c
    proc mut set(value: T)
    #imply_after(has == true)
    {
        this.data = .Value{value: value};
    }

// ...

a.set(1);
a.get(); // ok
```

Like `#imply_result` it is a promise, so it is checked at every `return` and at the end of the function.

### See also
* {{<link "generic types.md">}}
