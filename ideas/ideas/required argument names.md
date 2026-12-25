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
