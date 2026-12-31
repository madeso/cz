---
title: 'Modules and C++'
summary: '`import`, `export`, `#embed`, the standard library and attributes'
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

- The name of a module is a path that is relative to the file with the import, see below. If there is no such file it is searched for in the standard library.
- Two modules can't import each other.
- Private things that never are used are warnings.

### Other names

Everything that is exported can be imported at once, either to use it directly or with a name before it. A single name can also be changed:

```
from vector import #all;             // Vector and add
from vector import #all : v;         // v.Vector and v.add
from vector import add : add_vector; // add_vector
```

- With a `:` only the new name is imported, so `add` isn't available after the last two.
- A name in the file, or one that is imported by name, is used instead of the same name in a `#all`. If it is in more than one `#all` then it is a error to use it.
- `export` works in the same way, except for `#all : name`: `from vector export #all;` passes on everything.
- Macros are imported with the `@`, `from loops import @repeat : @again;`, and used as `loops.@repeat` with `#all : loops`.

### Folders

With these files

```
main.cz
player/utils.cz
enemy/utils.cz
```

`main.cz` can import from both of the `utils.cz`:

```
from player/utils import clamp;
from "./enemy/utils" import attack;
```

- `from utils import clamp;` is a error in `main.cz`, since there is no `utils.cz` next to it. In `player/health.cz` it is `player/utils.cz`.
- The path can also be a string, with or without `.cz`. Then it is always that file, and never something in the standard library. It is needed to get to a parent folder, `from "../enemy/utils" import attack;`, or if a name has a character that isn't allowed in a regular name.

### The standard library

`from array import Array;` is a file next to the one with the import if there is a `array.cz` there, and otherwise it is in the standard library. `from std/array import Array;` is always in the standard library, unless there is a folder named `std`.

There are only a few modules in it:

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

## Other files

`#embed` makes the content of a file a part of the program, with a path that is relative to the file with the code:

```c
from array import Array;

const license = #embed "license.txt";
const icon: Array<u8> = #embed "data/icon.png";
```

- It is a `string`, unless a array of `u8` is needed.
- A string has to be in UTF-8, and all line endings are `\n`. The array has the exact bytes in the file.

See {{<link "embed keyword.md">}}.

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
cz_add_executable(my_game)

# C++ code and libraries that the cpp attributes use
target_sources(my_game PRIVATE cpp/window.cc)
target_include_directories(my_game PRIVATE cpp)
```

This builds the compiler and then the program. All `.cz` files in the folder with the `CMakeLists.txt` are included, or in another folder if it is added after the name. A sub folder with a `CMakeLists.txt` of its own isn't included. `samples/external_project` is a complete example.

There are two more targets:

- `my_game-test` runs all tests, and the examples in the documentation. It uses the same C++ code and libraries as `my_game`. With `enable_testing()` before `cz_add_executable`, ctest runs it too.
- `my_game-doc` writes the documentation to the folder `doc` in the build folder, or the one after `DOC_DIR`. It is only built when you ask for it.

`cz_add_library` is the same, but there is no `main`:

```cmake
cz_add_library(shapes shapes DOC_DIR shapes_doc)
cz_add_executable(my_game game LIBRARIES shapes)
```

Now the modules in `shapes` can be imported in `my_game`, with a path from the folder of the library: `from math/circle import area;`. If there is a file with the same path next to the one with the import, then that is used instead. With the name of the library first, `from shapes/math/circle import area;`, it is clear which one it is. Use `IMPORT_NAME` in `cz_add_library` if it should be something else than the name of the target.

C++ code can also use the library as a regular static library. The name of the library is a part of all names in it: `area` in `math/circle.cz` is `cz_shapes__math__circle::area` in `shapes__math__circle.hpp`. `samples/35_library` does both. Two libraries with the same module in them, for example from the standard library, can't be linked to the same C++ program.

Next: {{<link "help from the compiler.md">}}
