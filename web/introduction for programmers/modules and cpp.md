---
title: 'Modules and C++'
summary: '`import`, `export`, the standard library and attributes'
weight: 70
---

## Modules

Each file is a module. Everything is private to the file unless it is marked with `export`:

```c
// vector.cz
export struct Vector { x: int; y: int; }
export func add(a: Vector, _ b: Vector): Vector { return Vector{x: a.x + b.x, y: a.y + b.y}; }
```

```c
// geometry.cz
from vector export Vector, add; // pass them on to those that import geometry
```

```c
// main.cz
from geometry import Vector, add;

proc main()
{
    _ = add(Vector{x: 1, y: 2}, Vector{x: 3, y: 4});
}
```

- Modules are found next to the file, and then in the standard library.
- Two modules can't import each other.
- Private things that never are used are warnings.

There are only a few modules in the standard library:

| Module | |
| --- | --- |
| `io` | `print` |
| `convert` | conversions between the built in types, like `string_from_int` and `f64_from_i64` |
| `memory` | `new`, `free` and `take` |
| `array` | `Array` |
| `dictionary` | `Dictionary` |
| `nullish` | `Nullish`, the trait for `??` and `?.` |
| `optional` | `Optional`, a value that could be missing |
| `random` | `random_int`, `random_float` and arrays of them |
| `sequence` | `range`, `map`, `filter` and other functions for pipelines |

See {{<link "no include files.md">}}.

## Calling C++

Attributes are written in `[]` before a declaration, or after it with `#attribute`. With the `cpp` attribute a function is implemented in C++, and this is how the standard library is made:

```c
func square_root(value: f64): f64;
#attribute [cpp(include: "<cmath>", code: "return std::sqrt(value);")]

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

The compiler can't see what the C++ code does, so it trusts you that a `func` doesn't have side effects. A `func` can't call a `proc` in C++, unless the attribute has `pure: true` to say that it only changes its arguments. `name` in the same attribute changes what the function is called in the generated C++. See {{<link "Attributes.md">}}.

## A project of your own

Add the repository with the compiler as a submodule, and use `cz_add_executable` in CMake:

```cmake
cmake_minimum_required(VERSION 3.31.1)
project(my_game LANGUAGES C CXX)

add_subdirectory(external/cz)
cz_add_executable(my_game main.cz)

# C++ code and libraries that the cpp attributes use
target_sources(my_game PRIVATE cpp/window.cc)
target_include_directories(my_game PRIVATE cpp)
```

This builds the compiler and then the program. The imported modules are found automatically. That means that CMake runs again when a `.cz` file is changed, list all modules after `MODULES` to avoid it. `samples/external_project` is a complete example.

Next: {{<link "help from the compiler.md">}}
