---
title: 'Functions may return anonymous structs'
summary: ' '
tags:
    - for-functions
    - no-identifier
---

```c
fun foo(): struct {int x;}
{
    return {x: 42};
}
```

Why? Some functions have a specific set of return variables and perhaps it's prefered to not have tuple, but also not need to name this structure due to the return value of `foo` being `FooReturn` would just be clutter.

### Proof of concept

The proof of concept compiler supports this with the same syntax for fields as in other structs:

```c
func divide(value: int, by: int): struct { quotient: int; rest: int; }
{
    return {quotient: value ./ by, rest: value % by};
}

let result = divide(7, 2);
print(string_from_int(result.rest));
```

Writing `struct { ... }` is the same as declaring a new struct and using its name. It can be used for return types, parameters, variables and fields:

```c
func length(line: struct { start: int; end: int; }): int { return line.end - line.start; }

let size = length({start: 1, end: 3});
let point: struct { x: int; y: int; } = {x: 1, y: 2};

struct Window { title: string; size: struct { width: int; height: int; }; }
let window = Window{title: "cz", size: {width: 4, height: 3}};
```

- It is always a new type, even if another struct has the same fields.
- `{x: 42}` without a name only works where it is known what struct is needed. This is the same for structs with a name, see {{<link "Implicit struct names.md">}}.
- `mut` parameters can't use it, since there can't be a variable of that type to call the function with.

`#auto` uses the type of the value instead. A function needs it to return the anonymous struct of another function, but it works with all types:

```c
func half(value: int): #auto { return divide(value, 2); }

func smallest(a: int, b: int): #auto
{
    if(a < b) return a;
    return b;
}
```

- All returns in a function need to have exactly the same type. The first one decides, so a number or a `{x: 42}` in a later return gets its type from the first.
- A recursive function can use `#auto` if there is a return before the recursive call.
- `#auto` can't be used for parameters or fields.

Structs with a name, and unions, can also be declared inside a function. It is the same as declaring them outside, but only that function can use the name:

```c
func area(width: int, height: int): int
{
    struct Size { width: int; height: int; }
    let size = Size{width: width, height: height};
    return size.width * size.height;
}
```

- The type can be used in the whole function, also before the declaration and outside of the block it is in. It can't be used for the parameters or the return type.
- Different functions can use the same name for different types, but the name can't be the same as something outside of the function.
- A `#auto` function can return it. The caller can use the value, but not the name.
