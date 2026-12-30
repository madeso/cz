---
title: 'Tuples'
summary: '`(int, string)`'
tags:
    - for-types
    - for-functions
---

A tuple is a few values together, for when the names of a struct don't add anything:

```c
func divide(value: int, by: int): (int, int)
{
    return (value ./ by, value % by);
}

proc main()
{
    let both = divide(17, by: 5);
    print(f"{both.0} {both.1}\n");        // 3 2

    let (quotient, rest) = divide(17, by: 5);
    let (_, only_rest) = divide(9, by: 5); // _ for the ones that aren't needed
    print(f"{quotient} {rest} {only_rest}\n");
}
```

### Why?

A function that returns two things needs a type for them. {{<link "Functions may return anonymous structs.md">}} is better when it isn't obvious what the values are, but for something like a minimum and a maximum, or a key and a value, a tuple is shorter.

### Proof of concept

All of this works in the proof of concept compiler:

- `(int, string)` is the type, and `(1, "a")` the value. There are at least two values, `(1)` is just a `1` with parentheses around it.
- Two tuples with the same types are the same type, unlike anonymous structs.
- The values are named `.0`, `.1` and so on. In a `var` they can be changed and used as `mut` arguments: `pair.0 = 2;`.
- `let (a, b) = pair;` makes a variable for each value, and `var (a, b)` makes variables that can change. There has to be a name or a `_` for every value. It is only for one level, so `(a, (b, c))` has to be done in two steps.
- What a tuple owns follows the same rules as for structs. With a `(int&, string)` the first value has to be moved or freed, and `let (a, b) = move pair;` moves it to `a`.
- They work in generic code, `func swap<A, B>(pair: (A, B)): (B, A)`, and `alias Entry = (string, int);` gives one a name.
- A type like `(int, int) => int` is a error, since the parameters of a function type have names, see {{<link "functions as values.md">}}.

Things that don't exist: `==` for tuples (structs don't have it either), names in a `for` or in parameters, and tuples in `#extend` and `{...value}`.

In the generated C++ it is a `std::tuple`.

### See also
* {{<link "Functions may return anonymous structs.md">}}
* {{<link "built in types.md">}}
