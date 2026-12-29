---
title: "Functions vs Procedures"
summary: "Gradually transform a codebase into a more functional"
tags:
  - declarations
  - for-functions
---

### Difference between functions and procedures

This terminology isn't reflected in the current state of the document, and outside of this section it's safe to assume whenever just functions are mentioned, that also applies to procedures.

- Functions may not modify arguments
- Functions may work on state but only state local to the function
- Functions may call procedures but only on local variables

### Why?

This would allow programs to easily transition to more "safe" code since the only side effect a function can have is visible via it's return argument.

### Modifying arguments

Arguments can only be modified if they are marked with `mut`, both in the procedure and in the call. A function can't have `mut` arguments, but it can call a procedure to modify its own variables.

```c
proc increase(mut x: int) { x += 1; }

func two(): int
{
    var x = 1;
    increase(mut x);
    return x;
}
```

### Can a function print to the console?

No, that is a side effect that isn't visible in the code. `print` is a procedure that is implemented in C++, and a function can't call those, not even via another procedure. It can call a function that it got as a argument, see {{<link "functions as values.md">}}.

This is what the proof of concept compiler does. It has to trust that a function implemented in C++ doesn't have any side effects. A procedure in C++ that only changes its arguments can say so with `[cpp(pure: true, ...)]`, and then a function can call it.
