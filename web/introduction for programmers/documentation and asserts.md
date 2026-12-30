---
title: 'Asserts, tests and documentation'
summary: '`#assert`, `#test` and `#doc`'
weight: 75
---

## Asserts

`#assert` stops the program if something isn't true. It is always checked, and it can be used in a `func` too:

```c
func average(sum: int, count: int): float
{
    #assert count > 0, "there has to be something";
    return sum / count;
}
```

The message is optional, and only evaluated if it is needed. If two values are compared then both of them are printed:

```
Stopped at a assert that isn't true:
main.cz:3:13: 'count > 0' is false, 0 > 0
there has to be something
```

The compiler remembers it, in the same way as for a `if`:

```c
struct Node { value: int; next: Node*?; }

func next_value(node: Node): int
{
    #assert node.next != null;
    return node.next.value;
}
```

`#assert false;` is for a place that never should be reached, so nothing has to be returned after it.

## Tests

A `#test` can be anywhere in a file. It works like in Catch2:

```c
func is_even(value: int): bool { return value % 2 == 0; }

#test "is_even"
{
    #check is_even(2);
    #check_false is_even(3);

    // the test runs once for each value
    let value = #generate(-4, 0, 100);
    #check is_even(value), "both numbers are even";
}

func not_a_test()
{
    #check is_even(1); // error: it can only be used in a #test
}
```

A `#section` is for tests that start in the same way. The test runs once for each of them, always from the start, and they can be in each other. `each` generates the values in anything that `for(values each value)` can use:

```c
from array import Array;
from random import random_ints;
from sequence import range;

#test "adding to a array" [arrays, slow]
{
    var values = Array [1, 2];
    #section "a few" { values.add(3); #check values.size() == 3; }
    #section "many"
    {
        // 2, 5, 8 and then three random ones
        let count = #generate(each range(2, to: 10, step: 3), each random_ints(3, from: 10, to: 100));
        for(var index = 0; index < count; index += 1) { values.add(index); }
        #check values.size() == count + 2;
    }
}

#test "wrong"
{
    #section { }
    let a = 1;
    #section { #check a == 1; } // error: all of them have to be next to each other
}
```

A test continues after a `#check` that fails, and stops at a `#assert`. The next test always runs.

The tests are always checked, but they aren't a part of a regular build. This makes a program that runs the tests in the file and in everything it imports, except for the standard library:

```
cz_compiler --tests -o some/folder main.cz
```

With cmake it is `cz_add_executable(name main.cz TESTS)`. Give the program a part of a name or a `[tag]` to only run some of them. Tests with the tag `hidden` only run that way, and the ones with `should_fail` pass if they fail.

See {{<link "built in test framework.md">}}.

## Documentation

Write `#doc` in front of something to document it. The text is markdown:

```c
#doc
{
    The part of the text that is between two places.

    #param text   where to look
    #param start  the first character to include
    #param end    the first one that isn't included
    #return       a empty string if the end is before the start
    #see length

    #example
    {
        #assert part("hello", from: 1, to: 3) == "el";
    }
}
export func part(text: string, from start: int, to end: int): string;
#attribute [cpp(code: "return end > start ? text.substr(static_cast<std::size_t>(start), static_cast<std::size_t>(end - start)) : \"\";")]

#doc { How long the text is, in bytes. }
export func length(text: string): int;
#attribute [cpp(code: "return static_cast<std::int64_t>(text.size());")]
```

- `#param`, `#return`, `#see` and `#example` are only tags if they are first on a line. The compiler checks that the names exist, and it is a warning to only document some of the parameters. `#param` uses the name in the function, and the page shows both names.
- `#see` is followed by a name, `Type.name` or a link. It has to be declared in the same module or imported.
- Braces in the text have to match. Write `\{` or `\}` if there only is one of them.
- Fields, variants and enum values can have a `#doc` too, but without tags. `#doc #module {}` is for the whole file.
- Types, `mut` and state hints are always shown, so there is no need to repeat them in the text.

### Examples

A `#example` is the code in a `proc`. It can use everything that is exported from the module, and other things are imported first in the example. A regular build only checks the syntax. This makes a program that runs all of the examples in a file, and stops if a `#assert` isn't true:

```
cz_compiler --examples -o some/folder text.cz
```

With cmake it is `cz_add_executable(text_examples text.cz EXAMPLES MODULES io)`.

### Pages

This writes a markdown page for each file and one with links to all of them. The code in the examples has to be correct:

```
cz_compiler --doc some/folder --doc-title "My library" text.cz other.cz
```

`--doc-format plain` is the default and only uses markdown. `--doc-format hugo` adds front matter and shortcodes, for a site that decides what it looks like. {{<link "standard library/_index.md">}} is made with that.

See {{<link "documentation-support.md">}}.

Back to the {{<link "introduction for programmers/_index.md">}}
