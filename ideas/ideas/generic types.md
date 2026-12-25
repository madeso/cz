---
title: 'Generic types'
summary: '`struct Optional<T>`'
tags:
    - for-types
---

Structs and unions can have types as arguments:

```c
struct Pair<A, B>
{
    first: A;
    second: B;

    func swap(): Pair<B, A> { return Pair<B, A>{first: this.second, second: this.first}; }
}

enum union Maybe<T> { None {}, Some { value: T } }

let pair = Pair<int, string>{first: 1, second: "a"};
let some: Maybe<int> = .Some{value: 1};
```

### Proof of concept

The example works in the proof of concept compiler, inside of a function or with `const`:

- The type arguments are always written, they can't be found from the values.
- Like templates in C++, a generic type is checked for each type it is used with. A function in it only has to work for the types it is called with, so `func sum(): A { return this.first + this.second; }` is fine as long as nothing calls it for a type without `+`. The downside is that errors aren't found until the type or function is used.
- There is no way to say what a type argument needs to support.
- `Pair<int, int>` is the same type everywhere, also when it is used in different modules.
- Functions, `type` and `alias` can't be generic, and generic types can't be declared in functions. `alias IntPair = Pair<int, int>;` works.

### See also
* {{<link "state-hints.md">}}
