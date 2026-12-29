---
title: 'Sequence-oriented programming'
summary: 'Is pipeline placeholder sufficient or does it need more?'
tags:
    - from-wikipedia
---

Functional like operators. Would pipeline be sufficient for this.

Task: Investigate with `itertools` from python functions, `<algorithm>` header from c++ and `IEnumerable<T>` methods + extensions from c#.

Task: learn functional programming

### Is the pipeline sufficient?

Yes. Together with {{<link "functions as values.md">}} the operators are regular functions, and {{<link "Pipeline-placeholder operator.md">}} connects them:

```c
from io import print;
from sequence import count_from, filter, map, first;

proc main()
{
    let squares = count_from(1) |> filter([](x) => x % 2 == 0) |> map([](x) => x * x) |> first(3);
    for(squares each x) { print(f"{x} "); } // 4 16 36
}
```

### Proof of concept

The module `sequence` in the standard library has the operators. The compiler doesn't know about it, except that `for(a each value)` works for everything with a `next`.

A sequence is a struct with `proc mut next(): Optional<T>`, that returns nothing when there are no more values. Each operator is a struct with the sequence before it, so the values are calculated one at a time and only when something asks for them. This is how `count_from` can go on forever.

| | |
|---|---|
| Start with | `range(0, to: 10)`, `count_from(1)`, `sequence(array)`, `view(array)` |
| Change to another | `map`, `filter`, `first`, `first_while`, `skip`, `skip_while`, `zip`, `chain`, `flat_map`, `sort` |
| Use the values | `to_array`, `reduce`, `count`, `any`, `all`, `find`, `group`, `for_each` |

- A sequence is a regular value. A loop, or one of the functions, works with a copy, so the same sequence can be used many times.
- `sort` has to go through all of the values before it knows what the first one is, so it never ends for something like `count_from`. The same goes for everything that uses all of the values.
- The values can't own something. For a `Array<Node&>` there is `view`, that is a sequence of `Node*`: `nodes |> view |> map([](node) => node.name)`. The array still owns everything, and using the sequence after something is freed is the same as for any other `Node*`, see {{<link "Helpful memory management.md">}}.
- `view` doesn't work for pointers that can be null, `Array<Node&?>`, or for structs with a pointer that owns something in them.
- A array isn't a sequence, write `array |> sequence` first.
- `next` is allowed to have side effects, but then a `func` can't loop over it.

The other way to do this is with only functions, where a sequence is a `(yield: (x: T) => bool) => bool`. That is less code, but the compiler doesn't know that a function that is a value doesn't keep `yield`, so it can't refer to any variables.

### See also

* {{<link "Pipeline-placeholder operator.md">}}
* {{<link "functions as values.md">}}
* {{<link "traits.md">}}
