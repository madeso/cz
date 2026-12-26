---
title: 'Functions and procedures'
summary: 'side effects, named arguments, pipelines and sections'
weight: 20
---

A `func` can only do things that are visible in what it returns. A `proc` can do anything:

```c
proc increase(mut x: int) { x += 1; }

func two(): int
{
    var x = 1;
    increase(mut x); // fine, x is a local variable
    return x;
}

func broken(): int
{
    print("hello"); // error: a func can't have side effects
    return 1;
}
```

- `mut` makes it possible for a function to change a argument. Only a `proc` can have it, and it has to be written in the call too, so you can see what could change.
- Other arguments behave like copies, but large ones aren't really copied.
- Functions can be used before they are declared.

See {{<link "Difference between functions and procedures.md">}}.

## Named arguments

All arguments except for the first one have a name, that has to be used in the call. Write two names to use another one than in the function, or `_` for no name:

```c
func distance(from start: int, to end: int): int { return end - start; }
func distance(from start: int, steps: int): int { return start + steps; }
func max(a: int, _ b: int): int { if(a > b) return a; return b; }

proc named()
{
    _ = distance(from: 3, to: 10);
    _ = distance(from: 3, steps: 10);
    _ = max(3, 10);
    _ = max(3, b: 10); // error: this argument has no name
}
```

This looks like overloading, but these are two different functions: `distance(from:to:)` and `distance(from:steps:)`. The types never decide what function is called. The order has to be the same as in the declaration, and arguments are always evaluated from left to right.

See {{<link "required argument names.md">}}.

## Pipelines

`|>` sends a value to the next step, where it is called `$`. If the step is only the name of a function then the value is the argument:

```c
func double(value: int): int { return value * 2; }

proc pipeline()
{
    // the same as print(string_from_int(double(20) + 1) + "\n")
    20 |> double |> string_from_int($ + 1) |> print($ + "\n");
}
```

See {{<link "Pipeline-placeholder operator.md">}}.

## Sections

`use` is for splitting a long function in parts, without having to move the parts to other functions. Only the listed variables can be used in the section, and only what is exported can be used after it:

```c
func calculate(x: int, y: int): int
{
    var a = x + y;
    use (x, mut a)
    {
        a += x;
        let c = a * 2;
    }
    with
    (
        export b = a + x;
        export c = ...; // the same as export c = c
    );
    return a + b + c;
}
```

See {{<link "sections inside a function.md">}}.

Next: {{<link "structs and unions.md">}}
