---
title: 'String formatting'
summary: '`f"{name:>10}"` and `t"{name}"`'
weight: 35
---

Put a `f` before a string to insert values in it. Anything can be written inside of `{}`, also strings with the same quotes. Write `{{` and `}}` to get `{` and `}`.

```c
func describe(name: string, fuel: int): string
{
    return f"{name} has {fuel * 2} liters, {{and this isn't a value}}";
}
```

Numbers, `bool` and `string` can be formatted. After a `:` is how to format it, with the [syntax from libfmt](https://fmt.dev/12.0/syntax/). The compiler checks both the syntax and that it can be used with the type:

```c
proc formats(name: string, fuel: int, price: float, width: int)
{
    print(f"[{name:>10}] [{name:*^10}]\n"); // right and center
    print(f"[{fuel:05}] [{fuel:#x}]\n"); // 00042 and 0x2a
    print(f"[{price:.2f}] [{price:{width}.1f}]\n"); // decimals, and a width that isn't known by the compiler
    print(f"{name:.2f}\n"); // error
}
```

## Templates

With a `t` instead of a `f` nothing is formatted. It is a `Template`, where the text and the values are separate. The function that gets it decides what to do with them, so it is possible to escape the values or to send them separately. A `string` can't be used as a `Template`, so forgetting to use a t-string is a error:

```c
from io import print;
from template import Template;

proc run_query(query: Template)
{
    for(query.values each x)
    {
        switch(x.value)
        {
            case Int(i): print(f"{x.expression} is the number {i.value}\n");
            case String(s): print(f"{x.expression} is the text {s.value:?}\n");
            case F32: print("f32\n");
            case F64: print("f64\n");
            case Bool: print("bool\n");
        }
    }
}

proc find_student(name: string)
{
    run_query(t"SELECT * FROM students WHERE name = {name}");
    run_query(f"SELECT * FROM students WHERE name = {name}"); // error
}

proc main() { find_student("Robert'); DROP TABLE students;--"); }
```

`strings` in the template is the text around the values, so there is always one more of them than there are `values`. What is after a `:` is in `format`, and it could be anything.

Read more in {{<link "ideas/string-formatting.md">}}.

Next: {{<link "generics and typedefs.md">}}
