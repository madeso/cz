# cz

CZ is a new programing language inspired by C. This repo contains the specification and reference implementation. The names comes from C and Z is a homeage to Dragonball Z (2 looks like Z and is the last letter and last "release").

What follows is a list of ideas, both ideas where c/c++ could be improved. None of which has been tested.

Roughly the plan is as follows (not necessarily in order):

1. Learn more langauges. In not particular order: more how types and include work in typescript.
2. Learn how zig, odin, rust and ada work in practice (aka implement at least 1 small app/game in each).
3. Implement a reference transpiler and reimplement that app and see areas where it sufferes and can be improved.
4. Evaluate if we(I) should continue on cz or switch efforts to improve the reference langauges the pain points since working on a language with someone is better than working alone.
5. Profit?

# Sample programs

- a small plattform game
- cli tool
- a simple 2d/3d renderer
- ui commands/ctrl+p sample
- json/kdl parser
- jai interpreter

# Using the compiler

There is a proof of concept compiler that transpiles CZ to C++. It needs CMake 3.31.1 and a C++20 compiler, and has only been tested with Visual Studio on Windows.

To write a program in a repository of its own, add this one as a submodule:

```
git submodule add https://github.com/madeso/cz.git external/cz
```

```cmake
cmake_minimum_required(VERSION 3.31.1)
project(my_game LANGUAGES C CXX)

add_subdirectory(external/cz)
cz_add_executable(my_game)
```

All `.cz` files in the folder and its sub folders are included, and one of them needs a `main`. Add a folder after the name to use another one. `my_game` is a regular CMake target, so it can use C++ code and libraries with `target_sources` and `target_link_libraries`. There are two more targets: `my_game-test` runs the tests and the examples in the documentation, and `my_game-doc` writes the documentation. `cz_add_library` is the same but for a library. `samples/external_project` is a complete example to copy.

`editor/vscode` has a extension for Visual Studio Code with autocomplete, navigation and refactoring.
