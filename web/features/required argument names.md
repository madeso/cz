---
title: 'Required/named argument names'
summary: 'Copied from switft'
tags:
    - from-swift
    - for-functions
---

This is copied from swift, not yet sure of the exact syntax. I've tried to describe swift below:

```c
proc write_log(message: string, prefix: string);
write_log("error message", prefix: ">>>");
```

Here all arguments must be named, except the first.

```c
proc write_log(message message: string, withPrefix prefix: string);
write_log(message: "QWERTY", withPrefix);
```

The arguments are now `message` and `prefix`. Since message is specified it is now required. The order is `published_name` followed by the `internal_name`.

In swift the first name rule doesn't apply to constructors.

You can avoid having a named argument by setting the `published_name` to `_`:

```
proc write_log(message: string, _ prefix: string);
write_log("error message", ">>>");
```

```
// for the first argument
proc write_log(message: string, prefix: string); // message is unnamed argument
proc write_log(_: string, prefix: string); // the message argument is unnamed and not used in the body

// for every argument but the first
proc write_log(message: string, prefix: string); prefix is named, the implementation uses the same name as the argument
proc write_log(message: string, _ prefix: string); // prefix is a unamed argument
proc write_log(message: string, prefix _: string); // the argument is named prefix, but it isn't used in the body
```

Design thoughts:

- Should named arguments be part of the the overload - yes
- The inconsequent first/rest arguments is weird - no, let's keep it for now
- Should the published name be specified in a attribute? - the cpp name is autmatic, but can be overridden in a attribute
- In what order are arguments evaluated? Should argument order be specified in general? What does zig and odin do? Should order always be left->right and we can supply a `#allow_reorder` prefix when calling a function to allow for optimization... - always left to right
- When talking about member functions such as `foo.bar()` ignore the implicit this argument when counting arguments

### Proof of concept

This is implemented in the proof of concept compiler:

```c
proc write_log(message: string, prefix: string);
write_log("error message", prefix: ">>>");

func distance(from start: int, to end: int): int { return end - start; }
distance(from: 3, to: 10);

func max(a: int, _ b: int): int;
max(3, 10);

proc grow(mut shape: Shape, by factor: float);
grow(mut shape, by: 2);
```

- A argument with a name always needs it, and a argument without one can't have it. The order needs to be the same as in the declaration.
- Published names can be keywords, since `from` is too useful.
- `mut` is before both names in the declaration, but after the name in the call: `proc f(mut from a: int)` is called with `f(from: mut x)`.
- `this` isn't counted, so in `foo.bar(1, y: 2)` the first argument is `1`.
- `value |> function` works even if the argument has a name, since there is no place to write it.
- Arguments, both sides of operators and fields in a struct literal are evaluated from left to right. A argument that isn't `mut` is the value from when it was evaluated, so in `add(x, increase(mut x))` the first argument is the old `x`.
- The names are a part of the C++ name, and it can be changed with a attribute: {{<link "Attributes.md">}}
- There is no `#allow_reorder`.

The names are a part of what function it is. This looks like overloading, but these are different functions with different names, `distance(from:to:)` and `distance(from:steps:)`:

```c
func distance(from start: int, to end: int): int { return end - start; }
func distance(from start: int, steps: int): int { return start + steps; }

distance(from: 3, to: 10);
distance(from: 3, steps: 10);
```

- The types are never used to find the function, so it's always clear from only the call what function it is. The exception is a `#overload`, see {{<link "Function overloads.md">}}. This also means that `func f(a: int)` and `func f(a: string)` can't both exist, since both are `f(_:)`.
- This works for functions in structs too. A struct can have a function with the same name as one in the struct it extends, if the argument names are different.
- `from a import distance;` imports all functions with the name, and they can be used together with functions from other modules that have other argument names.
- `value |> function` uses the function without a name for the argument. If there is none, then there can only be one function with one argument.
