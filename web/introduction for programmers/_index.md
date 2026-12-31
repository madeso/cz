---
title: 'Introduction for programmers'
summary: 'All of CZ, for those that already know another language'
---

CZ looks like C with some typescript and rust mixed in. This is a tour of everything that works today, for someone that has used a language like C++, C#, typescript or rust.

CZ is still in the idea stage. What is described here is what the proof of concept compiler accepts. It isn't a specification, and all of it could change. The pages link to the {{<link "features/_index.md">}} with the details and the reasons.

## Hello world

```c
// a comment
/* also a comment */

from io import print;

proc main()
{
    print("hello world\n");
}
```

The compiler transpiles to C++. It writes one `.hpp` and one `.cpp` for each module, that you compile with a regular C++ compiler. Programs that format strings or convert numbers to strings also need [libfmt](https://fmt.dev/):

```
cz_compiler -o some/folder main.cz
```

## The short version

If you only read one page, then these are the things that probably are different from what you are used to:

- A `func` has no side effects, and a `proc` can have them. `print` is a `proc`, so a `func` can't print.
- Nothing is converted automatically, not even a `i32` to a `i64`.
- `7 / 2` is `3.5`. Use `./` to divide ints, `7 ./ 2` is `3`.
- Arguments can't be changed, unless both the function and the call say `mut`.
- Arguments can have names, and those are a part of the name of the function.
- `setup({width: 1, height: 2})` works, a struct literal doesn't need the name if it is known what struct it is.
- A field without a default value has to be specified, it is never silently zero or random. Use `= #undefined` to not initialize it.
- Unused variables are errors, and so are variables with the same name as another one.
- `T&` is a pointer that owns what it points to, and `T*` is one that doesn't. There is no garbage collector and nothing is freed automatically, but forgetting to free is a compile error.
- The compiler remembers what you have checked. After `if(a != null)` you can use `a`, before it you can't.
- Macros work on the syntax tree and not on text, and their names start with `@`.
- A `case` with code needs a `break` or a `return` at the end, and the `break` leaves the `switch`. `x switch { case 1 => 2, default => 3 }` is a value. `a & b == c` is `(a & b) == c`.
- There are no exceptions, or classes with inheritance. Types only decide which function is called if you ask for it with `#overload`. There are also no `++`.

## What is missing

The largest thing that doesn't exist yet is reading from files or the console. None of the {{<link "ideas/_index.md">}} are implemented either.

The folder `samples` in the repository has more and larger examples, and `syntax.bnf` has the whole grammar.

## The pages
