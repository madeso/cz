---
title: 'Nullish coalescing operators'
summary: '`?` and `??` operator'
tags:
    - from-csharp
    - from-typescript
    - from-kotlin
    - for-types
---

Work like c#/kotlin nullable

```c
let name = user?.parent?.name ?? "nobody";
cache ??= load();
```

### Proof of concept

All of `??`, `?.` and `??=` are supported by the proof of concept compiler, for pointers that can be null (`T&?` and `T*?`) and for structs with the `Nullish` trait.

- `a ?? b` is `a` if there is something in it, and otherwise `b`. The left side is only evaluated once, and the right side only if it is needed.
- `a?.b.c(d)` is nothing if there is nothing in `a`, and then all of the rest is skipped, including the arguments.
- `a ??= b;` is `if(a == null) { a = b; }`, and for a struct `if(a.has_value() == false) { a.set(b); }`. After it `a` is known to not be null.
- A `int` can't be null, and there is no `int?`. So if `a?.b` isn't a pointer then it needs to have a `??` after it, that says what it should be instead. `a?.next` is a pointer, so there it is `null` that is missing.
- `a?.run();` can be used as a statement, that does nothing if `a` is missing. `a?.b = 1;` is a error.
- `a ?? b ?? c` is `a ?? (b ?? c)`. `??` is after `||` and before `|>`, but mixing it with `&&` or `||` without parentheses is a error since it isn't clear what is meant.
- It is a error if the left side never can be null.

Owning pointers follow the same rules as everywhere else:

- `a ?? b` only looks at the pointers if `a` is a variable, so it is a `T*`.
- If `a` is a new value or `move a` then the result owns it, and `b` has to give something away too: `find() ?? new(1)`.
- `a?.b` never gives something away from inside of `a`.

The trait is in the `nullish` module, and has to be written after the name of the struct:

```c
export trait Nullish
{
    func has_value(): bool;
    func get(): #auto;
}

struct Setting: Nullish
{
    text: string;
    func has_value(): bool { return this.text != ""; }
    func get(): string { return this.text; }
    proc mut set(value: string) { this.text = value; } // only for ??=
}
```

- `get` is only called when `has_value` has returned `true`. With {{<link "state-hints.md">}} on them this is checked too, like for the `Optional<T>` in `samples/12_optional`.
- `get` returns `#auto` in the trait, which means that it can be any type. For a `Optional<int&>` it is a `int*`, since the struct still owns it.
- The right side of `??` has the same type as `get`, so `optional ?? other_optional` doesn't work.

What is missing is `a?[0]` and `a?.(b)`.

### See also
* {{<link "Helpful memory management.md">}}
* {{<link "traits.md">}}
* {{<link "Pipeline-placeholder operator.md">}}
* {{<link "Pattern matching on union structs.md">}}