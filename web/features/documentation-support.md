---
title: "Documentation support"
summary: " "
tags:
    - header
    - documentation
---
I don't really like writing documentation in special comments so it would be nice support for a feature that is aware of the syntax so a editor or tool could use it more easily.

### References

### C++(...) "javadoc" doxygen comments
```cpp
/**
 * A brief history of JavaDoc-style (C-style) comments.
 *
 * This is the typical JavaDoc-style C-style comment. It starts with two
 * asterisks.
 *
 * @param theory Even if there is only one possible unified theory. it is just a
 *               set of rules and equations.
 */
void cstyle( int theory );
```
https://www.doxygen.nl/manual/docblocks.html

### C# xmldoc
```csharp
/// <summary>
/// Example using para tags:
/// <para>This is the first paragraph.</para>
/// <para>This is the second paragraph with double spacing.</para>
/// </summary>
public void FormattingExample()
{
    // This method demonstrates paragraph and line break formatting
}
```
https://learn.microsoft.com/en-us/dotnet/csharp/language-reference/xmldoc/recommended-tags

### Python docstring
```python
def kos_root():
    """Return the pathname of the KOS root directory."""
    global _kos_root
    if _kos_root: return _kos_root
    ...
```
https://peps.python.org/pep-0257/

### Proof of concept

In the proof of concept compiler `#doc` is a part of the syntax, and it is written in front of what it describes. It looks like javadoc, but with the same `#` as other keywords:

```c
#doc
{
    Whole numbers in order.

    #param start  the first value
    #param end    the value to stop before, it isn't included
    #return       a sequence that is empty if start >= end
    #see count_from
    #example
    {
        #assert (range(1, to: 4) |> count) == 3;
    }
}
export func range(start: int, to end: int): Range
```

The text is markdown and isn't parsed. It ends at the matching `}`, so braces have to match and a single one is written as `\{`. A word that starts with `#` is only a tag when it is first on a line.

Since the compiler knows about it, it can also find mistakes:

- The parameters in `#param` have to exist, `#return` needs a function that returns something, and the name in a `#see` has to be declared or imported.
- A unknown tag is a error.
- The code in a `#example` has the regular syntax. `cz_compiler --tests` makes a program that runs all of the examples together with the {{<link "built in test framework.md">}}, so an example that isn't correct any more is found by compiling and running it. `#check` works in a example too.

`cz_compiler --doc` writes the documentation as markdown pages, either plain or with shortcodes for hugo. The {{<link "standard library/_index.md">}} is documented like this.

#### Asserts

`#assert condition;` stops the program if the condition is false, and `#assert condition, "message";` also prints the message. It makes the examples useful as tests, but it can be used anywhere. After it the compiler knows that the condition is true, the same as in a `if`. There is no option to turn it off, since the code after it could depend on it.

#### Open questions

- A `#example` can't declare functions, only store functions in variables.
- What the examples print isn't checked.

### See also

- {{<link "Keywords may start with hash.md">}}
- {{<link "Attributes.md">}}
