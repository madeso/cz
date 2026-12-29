---
title: 'Variable declaration'
summary: '`const` vs `var` vs `let`'
tags:
    - declarations
    - for-functions
---

- `var` mutable variable (arguments use `mut`)
- `let` runtime constant
- `const` compile time constant

Bit constness work like c++

Design though:

- Compile time functions vs const-correct functions? How are they defined?
- Would it make sense to mark a function "compile time" instead of just running it compile-time?

### Fields in structs

Fields can also be declared with `var` or `let`, and `var` is the default:

```c
struct User
{
    let id: int;
    var name: string;
    age: int; // same as var
}
```

In the proof of concept compiler a `let` field works like in Swift, it can't change after the struct is created:

- `user.id = 2;` is a error even if `user` is a `var`. So is changing something inside of the field, and using it as a `mut` argument.
- The whole struct can still be replaced if `user` is a `var`, so `user = User{...user, id: 2};` is allowed.
- A `var` field can only change if the variable can, so a `let` variable still can't change at all.
