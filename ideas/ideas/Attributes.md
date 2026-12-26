---
title: Attributes
summary: "Similar to c#"
tags:
    - from-csharp
    - for-types
    - for-functions
---

Copied [from c#](https://learn.microsoft.com/en-us/dotnet/csharp/advanced-topics/reflection-and-attributes/).

Before variables, members, structs, functions etc... a attribute list can be applied. Theese should be seen as named "json like" data that can be used during reflection/compilation.

```csharp
[serializable]
struct Foo
{
};

fun fun_a([in][out] f32 x);
fun fun_b([out][in] f32 x);
fun fun_c([in, out] f32 x);
```

### Attributes after a declaration

A long attribute hides the name of the function. In the proof of concept compiler attributes can be written after a declaration too, with `#attribute`. It means the same thing as before it:

```c
export proc print(message: string);
#attribute [cpp(include: "<iostream>", code: "std::cout << message;")]
```

- It works for everything outside of functions, functions in structs, and types and variables in functions. Parameters, imports and variables in a `use` section can only have them before the name.
- There is one list for each `#attribute`, so in `func a(); #attribute [b] [c] func d();` the `c` belongs to `d`. Write `#attribute [b, c]` or several `#attribute` for more.
- Both can be used for the same declaration.

### Unused things

The proof of concept compiler warns about private things that are never used: functions, types, consts and imports. Parameters and local variables that are never used are errors. The `[unused]` attribute removes both.

```c
func on_click(x: int, [unused] y: int): bool { return x > 10; }
```

### Implementing functions in C++

The `cpp` attribute is used by the standard modules to describe how a function is implemented in the generated C++ code. `code` is the body of the C++ function and `include` is optional.

```c
export proc print(message: string);
#attribute [cpp(include: "<iostream>", code: "std::cout << message;")]
```

Use a string with several lines for longer code. The indentation is removed in the generated C++:

```c
func count_spaces(text: string): int;
#attribute [cpp(code: """
    std::int64_t ret = 0;
    for(const char c: text)
    {
        if(c == ' ') { ret += 1; }
    }
    return ret;
""")]
```

With a `r` before the string the `\` in the C++ code don't need to be escaped: `r"""std::puts("a\n");"""`.

A `func` can't call a `proc` that is implemented in C++, since it could do anything. Add `pure: true` if it only changes its arguments: `[cpp(pure: true, code: "values.clear();")]`.

On a `struct #array` or `struct #dictionary` the attribute has `type` instead of `code`, which is the C++ type that the values are stored in. See {{<link "built in types.md">}}.

### Names in C++

The name of a function in the generated C++ code is the name and all argument names, so `distance(from:steps:)` is `distance__from__steps`. Arguments without a name before the first one that has a name aren't included: `write_log(_:prefix:)` is `write_log__prefix` and `add(_:_:)` is only `add`. The name only depends on the function itself, so it doesn't change when other functions are added.

`name` in the `cpp` attribute replaces this name. It can be used both with and without `code`:

```c
[cpp(name: "distance_with_steps")]
func distance(from start: int, steps: int): int { return start + steps; }
```

The function is still in the namespace of the module. Using a name that already is used by something else in the module is a error. Functions in generic structs can't have a name, since there is one function for each type.

### Parameters that own nothing

With `[owns_nothing]` before a parameter the argument can't own anything. If it is a pointer then this is about what it points to, so `free` uses it to not lose what is inside of the thing that is freed. Before a function in a struct it is about `this`, like for `clear` in a array. See {{<link "Helpful memory management.md">}}.

Design thoughts:

- What does it mean to specify a "json like" when no arguments are defined? Would it be up to the type/arguments
- How are the types specified and accessed?
