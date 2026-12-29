---
title: "Pipeline-placeholder operator"
summary: "Use `|> $` to chain function calls"
tags:
  - from-twitter
  - for-functions
---

https://twitter.com/seanbax/status/1654121073053511682

```c
const x = foo()
    |> bar($)
    ;
```

versus

```c
const x = bar(foo());
```

### Why?

- It reads better.
- This is also simlar to how `|` works in the shell but extended to allow the argument to not be the "first" argument.

### Design note

* Use another reference than `$` here. Something like `value` that C# uses for property setters or `ans` that some calculators use. Perhaps a single `#` keyword?
* If `$` is not provided and line is a single "value", then treat it as sugar for passing the value as a argument: `const x = foo() |> bar`

### Proof of concept

This is supported by the proof of concept compiler. If `$` isn't used, and the right side is a function or a call, then the value is the first argument. These are the same:

```c
let a = 1 |> add_one;
let b = 1 |> add_one();
let c = 1 |> add_one($);
```

This also works with more arguments, `1 |> add(2)` is `add(1, 2)`. The first argument doesn't need a name then, even if the function has one for it.

- `|>` has the lowest precedence, so `a + b |> foo($) * 2` is `(a + b) |> (foo($) * 2)`.
- The left side is evaluated once, before the right side. `$` is a copy of the value, can't be modified and can be used many times.
- If the value could own something then `$` isn't a copy, see {{<link "Helpful memory management.md">}}.
- It is a error if the value isn't used, like in `1 |> add(2) + 3`. That isn't a call, so `$` has to be written.
- A `$` anywhere on the right side counts, except for in a function without a name or in a pipeline or `#case` with its own `$`. So `1 |> add(double($))` only has one argument.
- In a nested pipeline `$` is the value from the innermost one.

```c
name |> greet($, "!") |> print;
```

### See also
* {{<link "Sequence-oriented programming.md">}}
* {{<link "Nullish coalescing operators.md">}}
* {{<link "Pattern matching on union structs.md">}}

