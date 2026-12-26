---
title: 'Help from the compiler'
summary: 'find functions, and run code with errors'
weight: 80
---

If you know what you have but not what the function is called, then write `.()` and the compiler lists the functions that match. With a name it also suggests a declaration if there is no such function:

```c
func area(width: int, height: int): int { return width * height; }

proc unnamed()
{
    let a: int = .(2, 3); // error: could be area(2, height: 3)
    print(string_from_int(a));
}
```

See {{<link "Unnamed functions to be autocompleted.md">}}.

A program can also be compiled even if it has errors, with `--allow-errors non-syntax` or `--allow-errors all`. It works until it reaches the code with the error, and then it stops and prints what the error was. This is useful in the middle of a large change. See {{<link "Can build functions that has compile errors.md">}}.

Names that start with `#` are reserved for keywords, so new ones can be added without breaking any code. See {{<link "Keywords may start with hash.md">}}.

Back to the {{<link "introduction for programmers/_index.md">}}
