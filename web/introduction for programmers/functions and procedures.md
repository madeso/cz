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

This looks like overloading, but these are two different functions: `distance(from:to:)` and `distance(from:steps:)`. The types never decide what function is called, unless it is a overload. The order has to be the same as in the declaration, and arguments are always evaluated from left to right.

See {{<link "required argument names.md">}}.

## Overloads

`#overload` gives several functions a common name, and then the types of the arguments decide which one is called:

```c
func text_from_bool(value: bool): string { if(value) return "yes"; return "no"; }
func text_from_range(first: int, to last: int): string { return f"{first}-{last}"; }

#overload func to_text { string_from_int, text_from_bool, text_from_range };

proc overloads()
{
    print(to_text(3) + to_text(true) + to_text(1, to: 2)); // 3yes1-2
    print(to_text(1.5)); // error: there is no function for a f32
}
```

A `#overload func` can only have funcs, and a `#overload proc` can have both. They can be exported and imported like functions, also if the functions in them are private.

See {{<link "Function overloads.md">}}.

## Pipelines

`|>` sends a value to the next step, where it is called `$`. If `$` isn't used and the step is a function or a call, then the value is the first argument:

```c
func double(value: int): int { return value * 2; }

proc pipeline()
{
    // the same as print(string_from_int(double(20) + 1) + "\n")
    20 |> double |> string_from_int($ + 1) |> print($ + "\n");

    // these are the same
    let a = 20 |> double;
    let b = 20 |> double();
    let c = 20 |> double($);
    _ = a + b + c;
}
```

See {{<link "Pipeline-placeholder operator.md">}}.

## Functions as values

The type of a function is written like in TypeScript. A function without a name has a list of what it uses from the outside, like in C++, and then either a body or `=>` and the value to return:

```c
func make_adder(b: int): (a: int) => int
{
    return [b](a) => a + b; // b is copied
}

func twice(value: int, change: (x: int) => int): int
{
    return change(change(value));
}

proc repeat(times: int, action: (index: int) => void)
{
    for(var i = 0; i < times; i += 1) { action(i); }
}

func values(): int
{
    let add_ten = make_adder(10);
    var sum = add_ten(5);                             // 15
    sum += twice(1, change: [](x: int) { return x * 3; }); // 9
    sum += twice(1, change: add_ten);                 // 21

    // mut refers to the variable instead of copying it, and & does the same but can't change it
    repeat(3, action: [mut sum](index) { sum += index; });

    let wrong = []() => sum;         // error: sum isn't captured
    let kept = [&sum]() => sum;      // error: it could be used after sum is gone
    return sum;
}
```

A function that refers to a variable can only be used directly as a argument, and only for functions that don't keep it. See {{<link "functions as values.md">}}.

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
