---
title: bitset
summary: Mark variable and/or type as a bitset to only allow bit shifting on that variable.
tags:
    - for-type
---

Mark a expression or a enum as a bitset to only allow bit shifting.

```cpp
enum Bits {
    A = 1 << 0,
    B = 1 << 1,
    C = 1 << 2
}
Bits a = Bits.A;
Bits b = Bits.B;
Bits c = a | b; // error
Bits c = #bitset a | b;
```

```cpp
enum #bitset Bits {
    A,
    B,
    C
    // also auto counted the bits
}
Bits a = Bits.A;
Bits b = Bits.B;
Bits c = a | b;
```

Like c/c++ we can define the enum size too.

```cpp
enum #bitset Bits : u32 {
    A,
    B,
    C
}
```

### Proof of concept

The proof of concept compiler has both regular enums and `enum #bitset`:

```c
enum Color { Red, Green = 4, Blue }

enum #bitset Access: u32
{
    Read,       // 1
    Write,      // 2
    Execute,    // 4
    All = Read | Write | Execute,
    None = 0
}

proc main()
{
    let color: Color = .Red;
    var access = Access.Read | .Write;
    access &= ~Access.Write;
    if(access & .Read == .Read && access & .Execute == 0) { print("read only\n"); }
    let wrong = color | .Blue;      // error: Color isn't a bitset
}
```

- A enum is a type of its own, so it can't be compared with or used as a `int`. `color #as int` gets the value, but there is no way back since the `int` could be something that isn't in the enum.
- The enum isn't needed before the `.` when it's known what enum it is.
- In a regular enum, a value without a `=` is one more than the one before it. In a bitset it is the next bit that isn't used.
- What is after the `=` can only use ints and the values before it. Two values can be the same.
- The size can be any type of int, from `i8` to `u64`. A bitset can only be unsigned, so there is no bit that makes the value negative.
- If no size is specified then it is `i64` for a regular enum and `u64` for a bitset.
- Only bitsets have `|`, `&`, `^` and `~` (and `|=`, `&=` and `^=`). `~` only changes the bits that have a name, except for in the values of the enum where it is all bits (so `All = ~0` works). `<<` can only be used for the values in a enum.
- `0` can be used as a bitset, since it is the one without any bits.
- `&`, `|` and `^` go before the comparisons, so `a & b == c` is `(a & b) == c` and not `a & (b == c)` like in C.
- `#bitset a | b` isn't implemented. The result would have the type of a regular enum but not be one of its values, and then a `switch` with a case for each value wouldn't handle everything.

See {{<link "Support both open and closed enum structures.md">}} for how `switch` works.
