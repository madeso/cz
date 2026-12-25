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

### Unused things

The proof of concept compiler warns about private things that are never used: functions, types, consts and imports. Parameters and local variables that are never used are errors. The `[unused]` attribute removes both.

```c
func on_click(x: int, [unused] y: int): bool { return x > 10; }
```

### Implementing functions in C++

The `cpp` attribute is used by the standard modules to describe how a function is implemented in the generated C++ code. `code` is the body of the C++ function and `include` is optional.

```c
[cpp(include: "<iostream>", code: "std::cout << message;")]
export proc print(message: string);
```

Design thoughts:

- What does it mean to specify a "json like" when no arguments are defined? Would it be up to the type/arguments
- How are the types specified and accessed?
