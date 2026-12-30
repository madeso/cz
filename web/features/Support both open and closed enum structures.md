---
title: "Open and closed enum structures"
summary: "Rust enums vs a oop interface"
tags:
  - oop
  - from-rust
---

### Closed enum

Closed enum structures would be encompass both classical enums and rust enums/unions. "Pattern matching"/matching on type here would be great.

```c
struct Int { i: int; }
struct Float { f: float; }

enum union Var
{
    Int, Float, AnotherFloat { f: float }
}

let v: Var = ...;
switch(v) {
    case Int:
        // v is a Int in here
        print(string_from_int(v.i));
        break;
    case Float(value):
        // or name the value
        print(string_from_float(value.f));
        break;
    // compile error: AnotherFloat not matched...
}
```

A variant is either the name of a existing struct, or a struct that is declared inside the union. Both can be used in the same union. A struct declared in the union is named via the union:

```c
let a: Var = Int{i: 42};
let b: Var = Var.AnotherFloat{f: 4.2};
```

The value only needs a name if the switch isn't on a variable and the value is used.

A case has to end with a `break`, unless it always returns or continues the loop that it is in. Just like in C#, only a case without any code continues in the next one. `break` leaves the `switch`, and not the loop around it.

```c
switch(v) {
    case Int:
    case Float:
        print("a number");  // could be both, so v is still a Var
        break;
    default:
        print("something else");
        break;
}
```

The proof of concept compiler supports closed enums, both `enum union` and the classical ones. See {{<link "bitset.md">}} for the last kind.

### Switch on other things

`switch` also works for enums, `bool`, `int` and `string`. The values have to be known while compiling, and the same value can't be used twice.

`#case` is for everything else. It has a condition where `$` is the value in the `switch`, and it can be mixed with regular cases. The first one that matches is used:

```c
func describe(x: int): string
{
    switch(x)
    {
        case 0: return "nothing";
        case 1 + 1:
        case 3: return "a few";
        #case $ > 100 && $ < 200: return "many";
        #case is_even($): return "even";
        default: return "odd";
    }
}
```

- There has to be a case for each value in a enum, `enum union` or `bool`, or a `default`. All others need a `default`, and so does everything with a `#case`.
- A combination of bits doesn't have a name, so a bitset needs a `default` too.
- `default` has to be last.
- With `#case` any type can be used, like `float` or a struct.
- `$` is a copy, so a value that owns something can't be used with `#case`.

In `default`, `#values` is a array with all values that have a `case`, in the same order. It has the same type as the value in the `switch`:

```c
proc parse(text: string): bool
{
    switch(text)
    {
        case "yes": return true;
        case "no": return false;
        default:
            const values = Array<string> #values;
            print("Expected one of:");
            for(values each value) { print(" " + value); }
            return false;
    }
}
```

`#values` can't be used if there is a `#case`, since that could be any number of values, or with a `enum union`, since the cases aren't values.

The generated C++ is a `switch` when C++ allows it. For strings, `bool` and when there is a `#case`, the value is stored in a variable that is used in a `if`/`else`.

### Switch expression

A `switch` can also be a value, like in C#. Then it is after what it looks at, and each case has a value after `=>`:

```c
let orientation = direction switch : Orientation
{
    case .Up    =>
    case .Right => .East,
    case .Down  => .South,
    case .Left  => .West,
    default => return false,
};
```

It works in the same way as the statement, so `#case`, `$`, `#values`, naming the value of a variant and several cases with the same value can all be used. The differences are:

- Between the cases there is a `,`, and one after the last case is allowed.
- `: type` is optional. Without it all values need to have the type that is needed where the `switch` is, or the same type as the first one if that isn't known.
- A case can have a `return`, with or without a value, that leaves the function. Something before the `switch` could already be evaluated then, so it is only allowed when the `switch` is all of the value for a variable, assignment, `return` or another case.
- `switch` is evaluated after `#as` and before `*`, so `a + b switch { ... }` is `a + (b switch { ... })`.
- In a f-string there has to be `()` around it if it has a type, since a `:` is where the format starts.
- It can't be used in a `const`.

In the generated C++ it is a lambda that is called directly. If there is a `return` then it is a regular `switch` (or `if`/`else`) before the statement, that stores the value in a `std::optional`.

### Open enum

A open enum is more like a classical interface with virtual functions. This is to support adding additional "types" to something that is published.

This is a `interface`. It only has functions, and any struct with those functions can be used as one, also in modules that the interface knows nothing about:

```c
interface Shape
{
    func area(): int;
    proc mut grow(by: int);
}

struct Square: Shape
{
    width: int;

    func area(): int { return this.width * this.width; }
    proc mut grow(by: int) { this.width += by; }
}

proc main()
{
    var shape: Shape& = new(Square{width: 2});
    shape.grow(1);
    print(f"{shape.area()}\n"); // 9
    free(move shape);
}
```

- It isn't known how large the struct is, so a interface can only be used behind a pointer: `Shape&` owns the struct and `Shape*` only looks at it. A array of shapes is a `Array<Shape&>`.
- A `Square&` can be used where a `Shape&` or a `Shape*` is needed, and a `Square*` where a `Shape*` is needed. There is no way to get the `Square` back, and a interface can't be used in a `switch`. Use a `enum union` when the types are known.
- What a struct needs is the same as for {{<link "traits.md">}}: the same names, argument names and types. `: Shape` after the name of the struct is optional, and then a missing function is a error in the struct instead of where it is used. Functions from the struct it extends count too.
- As for all `T*`, only a `func` or a `proc` without `mut` can be called with a `Shape*`.
- A interface can be generic, like `interface Source<T>`. It can also be used as a trait, `func f<T: Shape>(shape: T*)`, and then the type is known when it is compiled.
- A struct that could own something can't become a `Shape&`, since `free` can't be used on something that still owns something else, and what is in it isn't known. It can still be used as a `Shape*`.
- A `proc` in a interface could do anything that one of the structs does. If the `proc` in any struct that is used as a `Shape` prints something, then a `func` can't call it through the interface. This is checked for the whole program.

Things that don't exist: fields, static functions, default implementations and `#auto` in a interface, and interfaces that extend other interfaces.

In the generated C++ a pointer to a interface has two parts, a pointer to the struct and a pointer to a table with the functions. So there is nothing extra in the structs, and they don't use C++ inheritance.
