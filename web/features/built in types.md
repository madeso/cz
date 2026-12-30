---
title: "built in types"
summary: "strings, dyn-arrays, optionals, dicts, iterators & tuples"
tags:
  - for-types
---

### About

Should the "types" be built in?

Types originally referred to strings, dyn-arrays, optionals, dicts, iterators & tuples, but perhaps also should include primitve types such as `i32` and `f32`. The advantage is that there would be no special rules and all types would work the same.

### Why?

Compiler and IDE can provide better hints. A possible optimization is that 7/31/63 bit integegers that can be null can be stored within their parent type, without needing additional storage needed. Cleaner syntax when there is only a vector and dictonary.

### Counterpoint

Just use hacks or a generic compiler hint structure. Using alternate implementations would be harder, perhaps a compile time initializer structure. If types were allowed to be looked up from usage/call graph analysis the clutter could perhaps be reduced.

### Alternative

Could some basic boolean logic be enough for a good enough editor experience? And types be implemented in a std library? For example using {{<link "./state-hints.md" >}}
### Proof of concept

Tuples are built in, see {{<link "tuples.md">}}.

In the proof of concept compiler arrays and dictionaries are types in the standard library, and the only thing that is built in is the syntax for the values. A struct is marked with `#array` or `#dictionary`, and the `cpp` attribute says what C++ type to store the values in:

```c
[cpp(type: "std::vector<T>", include: "<vector>")]
struct #array Array<T>
{
    func size(): int;
    #attribute [cpp(code: "return static_cast<std::int64_t>(cz_this.size());")]

    func has(index: int): bool { return index >= 0 && index < this.size(); }

    func get(index: int): T;
    #attribute [cpp(code: "return cz_this[static_cast<std::size_t>(index)];")]

    proc mut set(index: int, value: T);
    #attribute [cpp(pure: true, code: "cz_this[static_cast<std::size_t>(index)] = value;")]
}
```

These are the ones in the standard library:

```c
from array import Array;
from dictionary import Dictionary;

var numbers = Array [1, 2, 3];
var squares = Dictionary {(1: 1), (2: 4), (3: 9)};
let names = Array<string> [];

numbers[0] += squares[2];
squares[4] = 16;
```

- The type arguments are found from the values, or from what is expected: `let a: Array<f32> = Array [];`.
- `a[i]` is syntax sugar for `a.get(i)`, and `a[i] = v` for `a.set(i, value: v)`. Any struct can have those functions. It also needs `func has(i): bool`, and if it returns false the program stops and says where in the code it was. Changing a value in a `#dictionary` adds the key if it doesn't exist, so that never stops.
- What `a[i]` returns is a copy, so `a[i].x = 1` is a error.
- `get` also decides what the values and keys in `Name [...]` and `Name {(...: ...)}` are. The C++ type needs to have a constructor with a `std::initializer_list`, like the ones in the C++ standard library.
- The same key twice in a dictionary is a error, if they are literals.
- `for(array each value)` and `for(dictionary each key, value)` loop over the values. `each` is only a keyword there, so it can still be used as a name. The C++ type needs `begin` and `end`, and `first` and `second` in the values of a dictionary.
- `for(a each value)` also works for a regular struct with `func size(): int` and `func get(index: int)`. `size` is only called once, since the struct can't be changed inside of the loop. If `get` returns something that owns something, then the loop owns it and has to move or free it each time.
- A struct with `proc mut next()` also works, see {{<link "Sequence-oriented programming.md">}}.
- The values can own something, as in `Array<int&>`. The array then owns everything in it: it can't be copied, and has to be moved, or emptied with `for(move array each value)` where each value has to be moved or freed. `array[0]` can be looked at but not moved, since the compiler doesn't know which values that are left.
- The compiler can't see what the C++ code does with values that own something. A function that throws away values should be marked with `[owns_nothing]`, like `clear` and `set` in the standard library, and a function that keeps a value should have a `move` parameter and use `std::move`.
