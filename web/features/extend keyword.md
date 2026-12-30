---
title: 'Struct embedding'
summary: 'using the `#extend` keyword'
tags:
    - hash-keywords
    - for-types
    - keywords
---

Works like struct embedding in Golang

```c
struct Foo
{
    x: int;
}

struct Bar #extend Foo
{
   y: int;
}

let foo = Foo{x: 3};
var bar = Bar{...foo, y: 2}; // copy all variables from foo.
bar.x = bar.y;
```

### Proof of concept

The example works in the proof of concept compiler:

- `Bar` contains a `Foo`, and the fields in `Foo` can be used as if they were declared in `Bar`.
- Like in Go, `bar.Foo` is the extended struct. It can be changed, and used where a `Foo` is needed. `Bar` is still a different type, so `bar` can't be used as a `Foo`.
- A field can't have the same name as one in the extended struct, and only one struct can be extended.
- `...value` has to be first in the literal. The value can be the extended struct, something that it extends, or the same type as the literal.
- Fields after `...value` replace the copied values. This also works for structs that don't extend anything: `Foo{...foo, x: 4}`.
- All fields can be written without `...value` too: `Bar{x: 3, y: 2}`. The ones with a default value can be left out, see {{<link "Default values in structs.md">}}.
- Variants declared in a union and structs without a name can't use `#extend`.
