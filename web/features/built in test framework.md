---
title: 'Test framework'
summary: '`#test`, `#section` and `#check`'
tags:
    - test
    - build
    - hash-keywords
---

The tests are written next to the code, with keywords that are named like the macros in [Catch2](https://github.com/catchorg/Catch2):

```c
func clamp(value: int, between low: int, and high: int): int
{
    if(value < low) return low;
    if(value > high) return high;
    return value;
}

#test "clamp is always in the range"
{
    let value = #generate(-100, 3, 100);
    let result = clamp(value, between: 0, and: 5);
    #check result >= 0;
    #check_false result > 5, "the end is included";
}
```

### Why?

Tests that are a part of the language need no setup, and the compiler can write a good message since it knows what the values are. In the same file they can also test the functions that aren't exported.

### Proof of concept

All of this works in the proof of concept compiler:

- `#test "name" [tag, tag] { code }` is a `proc` that nothing can call. The name and the tags are optional, and two tests in the same file can't have the same name.
- `#check condition;` and `#check condition, "message";` fail the test if the condition is false, but the test continues. So unlike `#assert`, the compiler doesn't know that the condition is true after it.
- `#check_false` is the same for something that should be false.
- A `#assert` that fails only stops the current test, also when it is in the code that is tested. The same goes for a missing index, a pointer to something that is freed, and exceptions from C++.
- `#generate(a, b, c)` is a value. The test runs once for each of them, and once for each combination if there are several `#generate`. Only the value that is used is evaluated, so they can own something. It can be used in a `if` or a loop too.
- `each` in a `#generate` is for all values in something that a `for` can loop over: `#generate(-1, each range(0, to: 10), each more)`. These are all calculated and stored the first time, so they can't be pointers or own something, and there has to be at least one.
- `range` and `filter`, `map`, `first` and so on are in `sequence`. {{<link "standard library/random.md">}} has the random values.
- `#section "name" { code }` is one of several ways that a test can continue. The test runs once for each of them, from the start, and they can have more sections in them.
- `#check` and `#generate` can be used in functions without a name in a test, and in the code from a macro, but not in other functions.
- A test with the tag `should_fail` passes if a `#check`, `#assert` or something else fails each time that it runs. With `hidden` it only runs if the name or a tag is asked for. All other tags are only for selecting tests.
- Types can be declared in a test, but functions can't.

The tests are checked every time the file is compiled, so they can't stop working without anyone noticing. A private function that only is used in a test isn't unused. They aren't a part of the generated C++ unless it is asked for:

```
cz_compiler --tests -o some/folder main.cz
```

That is a program that runs the tests in the files and in everything they import, except for the standard library. It also runs each `#example` in the documentation, as a test with the tag `example`. There doesn't have to be a `main`, and it isn't called if there is one. With cmake, `cz_add_executable(name)` and `cz_add_library(name)` add the program as `name-test`, and also add it to ctest. A test that fails looks like this:

```
main.cz:12:12: 'result >= 0' is false, -100 >= 0
    in clamp is always in the range (main.cz:8:1)
    with -100 from #generate at main.cz:10:27
1 of 1 test failed
```

The arguments to the program decide what to run:

- `clamp` runs all tests with that in the name.
- `[math]` runs all tests with the tag, and `[math][slow]` the ones that have both.
- `~clamp` or `~[slow]` skips the ones that match.
- `--list` prints the names and tags instead.
- `--seed 123` gives the same random values each time. The seed is different each time without it, and is printed if a test fails.

### Sections

This is the same as in Catch2, except for two rules:

- A `#section` has to be directly in a `#test` or in another `#section`, and not in a `if` or a loop.
- All of them in the same block have to be next to each other. There can be code before the first and after the last one.

```c
#test "a file"
{
    let file = new(File{size: 1});
    #section "is closed" { free(move file); }
    #section "is given away" { store(move file); }
}
```

So the compiler knows that exactly one of them runs, and `file` is always moved after them. If there was code between them it would run both with and without the first section, and be harder to understand for both the compiler and whoever reads it.

### Random values

A test runs several times if it has sections or a `#generate`, and the random values are the same each time. Otherwise it wouldn't be the same test. Use `#generate(each random_ints(10, from: 0, to: 100))` to test with several of them.

Things that don't exist:

- `#check` in a function that a test calls, use a macro.
- Selecting a section from the command line.
- Finding `file.test.cz`, see {{<link "testing.md">}}.

### See also
* {{<link "testing.md">}}
* {{<link "documentation-support.md">}} has examples that are tested
