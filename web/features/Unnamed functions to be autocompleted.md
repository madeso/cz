---
title: "Unnamed functions to be autocompleted"
summary: "Specify arguments first and then find a matching function"
tags:
  - editor
  - no-identifier
---

### Unnamed functions to be autocompleted

- call a unknown function `.(a, b);` and `.foo(a, b);`

Autocomplete browser/compiler can suggest functions that match the arguments:

- arguments doesn't have to be in the correct order when searching
- additional arguments can be provided

Adding a additional identifier after `.` like `.petCat` can both help the developer with the context what the function is supposed to do. if multiplpe unnamed functions are used. If multiple unnamed functions are used, that graph could be used to find matching function names that would satisify all usages.

I think the goal of the feature is obvious but it would allow a programmer implement a function in a logical way and autocomplete the functions.

If no function can be found, the function can be more safely generated and more easily implemented since it could be called at a later stage it is more likely that both the use case and the types are well known compared to the object oriented `foo.<autocomplete>` workflow.

### Proof of concept

The proof of concept compiler supports both `.(a, b)` and `.foo(a, b)`. The function isn't decided so it is always a error, but the error lists the functions that match, best match first:

```c
func area(size: Size, scale: int): int { /* ... */ }

let a: int = .(2, size);
// error: The function to call isn't decided
// note: could be area(size, 2), declared as: func area(size: Size, scale: i64): i64
```

- The arguments can be in any order, and a function can have more parameters than there are arguments.
- The return type has to match if it is known how the result is used.
- All calls to the same name in a file have to match the same function. Calls without a name are independent.
- In a pipeline the next step is used to find out what type is needed, so `a |> .($) |> print` only finds functions that return a string.
- Functions that need to be imported are also found, even if no other file imports them.
- A function can't call a procedure that has side effects. Those are still suggested, together with all functions that would have to be changed to procedures:

```c
func greet() { .("hello"); }
proc main() { greet(); }
// note: could be print("hello") if it is imported from 'io' and 'greet' is changed to a proc, declared as: proc print(message: string)
```

The last three can be turned off with `--no-suggest-pipeline`, `--no-suggest-not-imported` and `--no-suggest-impure`.

With `--suggest-sub-folders` functions in sub folders are also found. Files there can't be imported, so the suggestion includes what files to move.

If nothing matches, the compiler suggests a declaration that works for all calls:

```c
let happy: bool = .pet(cat, 2);
// note: no function matches, it could be declared as: func pet(cat: Cat, arg2: i64): bool
```
