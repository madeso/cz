---
title: 'Helpful memory management'
summary: 'Like vale'
tags:
    - from-vale
    - memory
---

Introduce concept of owning pointers and explicit move statement. Get inspired by other languages like [vale](https://verdagon.dev/blog/single-ownership-without-borrow-checking-rc-gc)

Add owning pointers with all the rules. use `&` for owning pointers instead of ^, and `*` for pointers that don't own anything. Add `?` if it can be null. use null for null pointers.

### Proof of concept

The proof of concept compiler has two kinds of pointers to things on the heap:

- `T&` owns what it points to. There is only one owner.
- `T*` doesn't own anything, and can only be used to look at things.

Both are never null, unless there is a `?` after them: `T&?` and `T*?`.

```c
from memory import new, free, take;

struct Ship { fuel: int; }

func range_of(ship: Ship*): int { return ship.fuel * 10; }
proc refuel(mut ship: Ship&) { ship.fuel += 5; }
func scrap(move ship: Ship&) { free(move ship); }
func fuel_or_zero(ship: Ship*?): int { if(ship == null) return 0; return ship.fuel; }

proc main()
{
    var ship = new(Ship{fuel: 1});
    refuel(mut ship);   // can change it, but main still owns it
    _ = range_of(ship); // only looks at it
    scrap(move ship);   // scrap takes over the ship
    refuel(mut ship);   // error: 'ship' is moved, so it can't be used until it gets a new value
}
```

**Owning**

- Nothing is freed automatically. When a variable goes out of scope it has to be moved, freed or known to be `null`, and the same goes for a variable or field that gets a new value. Otherwise it is a error.
- Something that owns can't be copied, only moved with `move`. This includes structs and unions with a `&` in them.
- A variable that is moved can't be used until it gets a new value. If it only is moved in one branch then it can't be used after it, and it is a error if the other branch still owns something.
- A argument is only borrowed. With `move` before the parameter the function takes over the value, and then the call needs `move` too.
- A part of something can be moved too, like `move node.next`. After that `node` can't be used as a whole until `next` has a new value, except for that `free(move node)` is fine if nothing else is left in it.
- `mut` arguments belong to the caller, so something moved out of them needs a new value before the function ends. `take(mut list.head)` does both for something that can be `null`: it moves the pointer and leaves `null`.
- In a expression the word `move` is only a keyword before a name, `$` or `*`, so functions can still be called `move`.

**Not owning**

- A `T&` decays to a `T*` when that is what is needed, like in C++ where a array decays to a pointer: `let view: Ship* = ship;`. Something has to own it, so `let view: Ship* = new(...);` is a error.
- A `T*` can be copied and stored, so a child in a tree can have a pointer to its parent.
- `let view = ship;` is still a error, since it isn't clear if it should be moved or only looked at.
- A function that returns `#auto` returns a `T*` if the value is a `T&` that isn't moved. This is how `get` in a `Optional<T>` can return a `int*` for a `Optional<int&>`, and a `int` for a `Optional<int>`.
- It isn't possible to change something with a `T*`. If it was, then a `func` could have side effects that aren't visible in the call. Changes from the owner can be seen, so the compiler forgets what it knows about things behind a `T*` when something on the heap could have changed.

**Comparing**

```c
a == b    // do they point to the same thing?
*a == *b  // are the values the same?
```

- `==` and `!=` work between a `T*` and a `T*` or `T&`, with or without `?`. Two that are `null` are the same.
- Comparing two `T&` is a error, since there is only one owner they never point to the same thing.
- `<` and `>` are errors, the order in memory doesn't mean anything.
- If `a == b` and one of them can't be `null`, then the compiler knows that the other one isn't `null` either.
- A dangling pointer can be compared, since what it points to isn't used. With `--dangling ignore` it could be the same as something new, that got the same place in memory.

**Dangling pointers**

A `T*` can still be there after what it points to is freed, and this isn't found by the compiler. What happens when it is used is decided by a option:

- `--dangling stop` stops the program and prints where the pointer was used. This is the default.
- `--dangling ignore` checks nothing. It is faster, but like in C++ anything could happen.

**Pipelines**

- `a |> f` is the same as `f(a)`, so `ship |> range_of` only looks at the ship.
- `move ship |> scrap` gives the ship to the pipeline, and `$` gives it to the function. The same goes for new values: `new(1) |> free`.
- The right side has to take over what the pipeline owns, or it would be lost: `new(1) |> look_at` is a error.

**Null**

- What a pointer points to can only be used when it is known that the pointer isn't `null`, see {{<link "state-hints.md">}}. Hints can compare with `null`, and `#imply_after(return != null)` is about what a function returns.
- A pointer that is known to not be `null` can be used where one without `?` is needed. The other way always works, except for `mut` arguments since the function could change it to `null`.
- Only a pointer with `?` can be compared with `null`, otherwise the answer is always the same.
- `.` works directly on a pointer, and `*pointer` is the whole value.
- `a #as int * b` is a multiplication. After `#as` the `*` only belongs to the type if there is nothing to multiply with.

**The memory module**

- `new`, `free` and `take` are regular functions and not a part of the language, see {{<link "generic types.md">}} for how they can be used with any type.
- `free` can't free something that still owns something else, so a list has to be freed one node at a time. This is from the `owns_nothing` attribute on its parameter.
- `new` and `free` are `func`, since nothing outside of the function can notice if memory is used.
- With `--dangling stop` the generated C++ uses `std::shared_ptr` and `std::weak_ptr`, but there is only one `shared_ptr` to each thing. With `--dangling ignore` it is `std::unique_ptr` and `const T*`. With `--allow-errors` something that isn't freed is freed by C++, so those errors don't stop the program.

**What is missing**

- Something that owns can't be given a name with `case X(name)`, use `case X:`.
- A `T*` can only point to all of something on the heap, not to a field in it or to a local variable.
- Values that could be missing without being on the heap still need something like `Optional<T>`. `int?` is a error, so `?` isn't the same as in C#. But `??` and `?.` can be used with both, see {{<link "Nullish coalescing operators.md">}}.
