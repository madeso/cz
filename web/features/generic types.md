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
- What a type argument needs to support can be written with a trait, as in `struct Set<T: Hash>`. See {{<link "traits.md">}}.
- `Pair<int, int>` is the same type everywhere, also when it is used in different modules.
- `type` and `alias` can be generic too, as in `alias Twice<T> = Pair<T, T>;`. See {{<link "Strong typedefs.md">}}.
- Generic types can't be declared in functions.

Functions can be generic too, but there the types are never written. They are found from the arguments, or from how the result is used:

```c
func first<T>(a: T, b: T): T { _ = b; return a; }

let a = first("a", b: "b"); // T is string
let b: i32 = first(1, b: 2); // T is i32
```

- It is a error if a type can't be found. `null` has no type of its own, so it isn't enough.
- They are also checked for each type they are used with.
- Functions in a struct can't have their own types, only the ones from the struct.
- In a function that is implemented in C++ the types have the same names as in CZ: `[cpp(code: "return std::make_unique<T>(std::move(value));")]`. This is how `new` works, see {{<link "Helpful memory management.md">}}.

### See also
* {{<link "traits.md">}}
* {{<link "state-hints.md">}}
