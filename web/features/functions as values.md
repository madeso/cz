---
title: 'Functions as values'
summary: '`let add = [b](a: int) => a + b;`'
tags:
  - declarations
  - for-functions
---

A function can be stored in a variable, be a argument for another function, or be returned from one.

```c
func make_adder(b: int): (a: int) => int
{
    return [b](a) => a + b;
}

func example(): int
{
    let add_ten = make_adder(10);
    return add_ten(5); // 15
}
```

### The type

The types are written like in TypeScript: `(a: int) => int`, `(name: string, mut count: int) => void` or `() => bool`. The names only explain what the parameters are. They aren't a part of the type, and the arguments in a call to the value never have names. `mut` and `move` are a part of the type.

The type is a regular type, so it can be used in structs, in arrays and in generics. `alias Test<T> = (value: T) => bool;` gives it a shorter name.

### Functions without a name

What a function needs from the outside is written in front of the parameters, like in C++. After the parameters there is either a regular body, or `=>` and the value to return.

```c
[a, b](x: int): int { return a + b + x; }
[a, b](x: int) => a + b + x
```

The types of the parameters aren't needed when the function is used where the type is known, for example as a argument. The return type is never needed.

| | |
|---|---|
| `[a]` | a copy of `a`, from when the function was created. It can't be changed. |
| `[&a]` | refers to `a` without copying it. It can't be changed. |
| `[mut a]` | refers to `a`, and can change it. |
| `[a = b + 1]` | a new name for the copy of a value. |
| `[=]` | copies everything that is used. |
| `[&]` | refers to everything that is used. |

`mut` is different from C++, but it's the same as in calls. A `&` that can change a variable would be easy to miss.

### Functions with a name

The name of a function is also a value: `let f = add;` or `map(numbers, change: double)`. If there are several functions with that name, then the expected type decides which one it is.

### References

A variable could be gone when a function that refers to it is called. A function with `[&a]` or `[mut a]` can therefore only be used directly as a argument, and only if the function it is a argument for doesn't keep it:

```c
proc for_each(list: Array<int>, action: (x: int) => void)
{
    for(list each x) { action(x); }
}

func sum(list: Array<int>): int
{
    var ret = 0;
    for_each(list, action: [mut ret](x) { ret += x; });
    return ret;
}
```

Nothing has to be written to say that `for_each` doesn't keep `action`, the compiler can see that it only is called.

### Functions and procedures

There is only one kind of type, so a `func` can have a parameter with a function that prints something. The one that is responsible is the function that *creates* the value, so a `func` can't create a function that prints, or use `print` as a value. This way the rule still holds: if a `func` calls something that prints, it got it from a `proc`.

### Proof of concept

This is supported by the proof of concept compiler, where the type is a `std::function`.

- A function can't own something, so `[a]` where `a` is a `T&` is a `T*` in the function. Other values that own something can't be captured by copy.
- A captured variable that isn't used is a error, like for other variables. So is a parameter with the same name as a variable around the function.
- `this` is captured in the same way as a variable, `[&this]`.
- `=> value` is for a single value, and `=> { return value; }` is a error. In a pipeline the value ends at the next `|>`: `1 |> [](x) => x + 1 |> print_int`.
- Nothing is known about a variable from `[mut a]`, like if it is null, since the function could be called many times.
- C++ code in a `cpp` attribute could do anything with a function, so it can't get one that refers to variables. The same goes for a function that is a value.
- A generic function can't be a value, and neither can one with `#imply_require`, `[owns_nothing]` or a function on a object. Write a function that calls it instead: `[](a) => same(a)`.
- Functions can't be compared, be a `const`, or call themselves if they don't have a name.

### See also

* {{<link "Difference between functions and procedures.md">}}
* {{<link "Pipeline-placeholder operator.md">}}
* {{<link "required argument names.md">}}
* {{<link "buddy functions - local functions.md">}}
