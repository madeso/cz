---
title: 'Function overloads'
summary: '`#overload func area { area_of_box, area_of_circle };`'
tags:
    - for-functions
    - from-cpp
    - from-csharp
---

The types are normally never used to find a function, and two functions can't have the same name unless the argument names are different. `#overload` is how to ask for it: it gives several functions a common name, and the types of the arguments decide which one a call uses.

```c
func area_of_box(box: Box): f32 { return box.width * box.height; }
func area_of_circle(circle: Circle): f32 { return circle.radius * circle.radius * 3.14; }

#overload func area { area_of_box, area_of_circle };

area(box);    // the same as area_of_box(box)
area(circle); // the same as area_of_circle(circle)
```

- It is decided while compiling. The generated code calls the function directly.
- All functions still have a name of their own, that can be used when it isn't clear what the overload does.
- A `#overload func` can only have funcs. A `#overload proc` can have both funcs and procs, and a func can still use it as long as the function that is called is pure.
- With `export` other files can import it, even if the functions in it are private. A file can also make a overload of functions that it has imported.
- The name can't be the same as for a function, but a overload can have other overloads in it. That is how to add more functions to one from another file: `#overload func to_text { std_to_text, text_from_box };`
- The functions can be generic, but not functions in a struct.

### Which function is called?

First the number of arguments, their names and `mut` have to be the same. Of the functions that are left, it is the one that fits best:

1. The exact type. For a number in the code that is `int` or `float`, and for a struct without a name all fields have to match.
2. Another type that the value can be used as. A `1` can be a `i32` or `f64`, a `Circle` a `Shape`, and a `T&` a `T*`.
3. If they are the same, then a regular function is better than a generic one. `Array<T>` is better than `T`, and `T: Trait` is better than only `T`. This also means that a generic function where everything fits exactly is better than one that needs another type. A trait that the type doesn't have means that the function can't be used.

One function has to be at least as good as the others for all arguments, and better for one of them. Otherwise it is a error:

```c
func small(x: u8): int { return 1; }
func large(x: i32): int { return 2; }
#overload func size { small, large };

size(1);         // error: both are equally good
size(1 #as i32); // ok
size("text");    // error: none of them can be used
```

- What the result is used for makes no difference.
- Two functions that need exactly the same arguments is a error in the overload, also if nothing calls it.
- `null`, `.Name`, `{x: 1}` and functions without a name work if there is only one function where they fit.
- As a value, `let f: (box: Box) => f32 = area;` is the function with those arguments.

### See also
* {{<link "required argument names.md">}}
* {{<link "Difference between functions and procedures.md">}}
* {{<link "generic types.md">}}
