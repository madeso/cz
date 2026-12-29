---
title: "Built in string formatting"
summary: '`f"{name:>10}"` and `t"{name}"`'
tags:
    - for-functions
    - from-python
    - react
---
Add syntax for constructing formatted strings. Use the prefixes from Python and the format syntax from libfmt:

```c
let text = f"{name:>10}: {fuel * 2} liters, {price:.2f}, {{not a value}}";
run_query(t"SELECT * FROM students WHERE name = {name}");
```

### f-strings

A f-string is a `string`. There can be any expression inside of `{}`, also strings with the same quotes. The first `:` that isn't inside of `()`, `[]` or `{}` is the start of the format, that is everything that [libfmt](https://fmt.dev/12.0/syntax/) has:

`[[fill]align][sign][#][0][width][.precision][L][type]`

- The width and precision can be values too, `{price:{width}.{decimals}f}`.
- The compiler checks the format, both the syntax and that it can be used with the type. `{name:.2f}` is a error if `name` is a string.
- Numbers, `bool` and `string` can be formatted. A strong typedef is formatted like the type it is declared as.
- `!r` and `{name=}` from Python aren't in libfmt, so they don't exist.

### t-strings

A t-string is a `Template`. Nothing is formatted, instead the text and the values are separate so that the function that gets it can decide what to do. It is a regular struct in the standard library:

```c
export enum union TemplateValue
{
    Int { value: i64 }, // all of the signed ones
    UInt { value: u64 }, // and the unsigned ones
    F32 { value: f32 },
    F64 { value: f64 },
    Bool { value: bool },
    String { value: string }
}

export struct Interpolation
{
    value: TemplateValue;
    expression: string; // how the value was written, `name`
    format: string; // what is after the :, `>10`
}

export struct Template
{
    strings: Array<string>; // what is around the values, so there is always one more of these
    values: Array<Interpolation>;
}
```

- There is no conversion between `string` and `Template`, and that is what stops "bobby tables".
- The format isn't checked, since the function that gets it decides what it means. A value in the format, `{name:{width}}`, is inserted in it.

### Proof of concept

Everything above works in the proof of concept compiler, and it uses libfmt in the generated code.

- The generated code needs libfmt 12 if there is a f-string in it, or if it uses the `convert` module. `cz_add_executable` adds it.
- `Template` doesn't need to be imported to write a t-string, only to write the name of the type.
- A width or precision that is negative stops the program.
- `L` uses the locale in C++, and nothing in CZ changes that, so it makes no difference.
- They can't be used in a `const`.
- A string with a single quote has to end on the same line, and so does what is inside of `{}`. With `"""` or `'''` both can have several lines, like in python.
- A `r` before or after the `f` or `t` means that there are no escape sequences: `rf"C:\{folder}"`.

### Left for later

- Format structs, unions and arrays. A trait could be used for that.
- More types in a `Template`.

It would be nice if it could be extended to also handle custom markup for
1. console coloring
2. template strings
3. react html-like constructions

## References
### swift
```swift
let temperature = 39
let weatherStatement = "The temperature is \(temperature) degrees."
```
https://www.dhiwise.com/post/understanding-swift-strings-manipulating-text-in-swift

### c#

```csharp
var name = "Mark";
var date = DateTime.Now;

Console.WriteLine("Hello, {0}! Today is {1}, it's {2:HH:mm} now.", name, date.DayOfWeek, date);
Console.WriteLine($"Hello, {name}! Today is {date.DayOfWeek}, it's {date:HH:mm} now.");
```
https://learn.microsoft.com/en-us/dotnet/csharp/language-reference/tokens/interpolated

Console color markup
```csharp
AnsiConsole.Markup("[maroon on blue]Hello[/]").
AnsiConsole.Markup("[underline red]Hello[/] World!");
```
https://spectreconsole.net/

### c++

```
fmt::print("The answer is {}.", 42);
```
https://fmt.dev/12.0/syntax/

### js/ts
Javascript/typescript uses backtick
```ts
const argument = "argument";
const str = `This is a formatted string ${argument}`
```

### Python
Python uses prefixes which is nice with "template" t-strings to solve "bobby tables" vulnerability

```python
from my_database_library import execute_sql

def get_student(name: str) -> dict:
    query = f"SELECT * FROM students WHERE name = '{name}'"
    return execute_sql(query)

get_student("Robert'); DROP TABLE students;--")
```

vs the safe version

```python
from string.templatelib import Template
from my_database_library import execute_sql_t

def get_student(name: str) -> dict:
    query = t"SELECT * FROM students WHERE name = '{name}'"
    return execute_sql_t(query)

get_student("Robert'); DROP TABLE students;--")
```

where the query variable instead of being a string is a "template" type that users can parse.
```ts
using Template = ({type: 'interpolation', value: string} | string)[];
```

https://davepeck.org/2025/04/11/pythons-new-t-strings/