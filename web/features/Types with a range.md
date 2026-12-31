---
title: 'Types with a range'
summary: '`#range`, `#mod` and `#fixed`, like ada'
tags:
    - from-ada
    - for-types
---

> You can, and should, define your own types for the domain you are
> modelling. But you can use the standard types to start with and then
> replace them later with your own types, this could be called a form of
> gradual typing.

A `type` of a number can have a rule after it:

```c
type Degrees = int #range 0...360;     // both 0 and 360 are included
type Angle = f32 #range 0.0...360.0;
type Positive = int #range 1...;       // or ...10 for only a largest value
type Wrapped = int #mod 360;           // 0 to 359
type Price = int #fixed 0.01;          // 1.25 is stored as 125
type Discount = Price #range 0...50.5;
```

The numbers have to be known while compiling. They can be calculated with `+`, `-` and `*`, and use a `const` that is declared outside of the functions. The rules belong to the new type, so they can't be used with `alias`.

### Range

```c
func average(a: Degrees, b b: Degrees): Degrees { return (a + b) ./ 2; }

let a: Degrees = 400; // error: 400 isn't in Degrees, which is 0 to 360
```

- Values that are known are checked while compiling. Everything else is checked when the program runs, and it stops if the value is outside of the range. In a `#test` only that test stops.
- Only the result of a calculation is checked, so `a + b` can be more than 360 in `average`. It is also possible to compare with something outside of the range, `a + b > 360`.
- `#as` doesn't change the value to one that is in the range, so `x #as Degrees` is checked too.
- A type that is made from one with a range has the same range, and can only make it smaller.
- Functions implemented in C++ are trusted, and so is `#undefined`.

### Modulo

`+`, `-`, `*` and `-x` wrap around, and the result is never negative: with a `Wrapped` that is 0, `x - 1` is 359.

- A number in the code has to be one of the values, so `x + 400` is a error. `400 #as Wrapped` is a error too. For a value that could be larger, use `(x % 360) #as Wrapped`.
- It is only for ints, and the largest modulus is 2147483647.

### Fixed

The value is stored as a int with the number of steps, so there are no rounding errors in `0.1 + 0.2`.

```c
let price: Price = 19.99;
let total = price * 3;           // 59.97
let part = total / 7;            // 8.57, rounded
let ratio: f64 = total / price;  // 3.0
print(f"{total:>10}\n");         // always with all of the decimals
```

- The step is 1 divided by a int, like `0.01` or `0.25`, with at most 9 decimals.
- `+`, `-` and `%` are exact. `*` and `/` are rounded to the nearest step, and away from zero if it is in the middle.
- It can be multiplied with and divided by a regular int. Everything else needs the same type on both sides.
- `/` returns a float if that is what is needed. So `let x: f64 = price / 1;` converts it.
- A number in the code has to be a multiple of the step, so `1.255` is a error.
- `#as int` removes the decimals, so `price #as int` is 19 and `-1.99` is `-1`. The other way is exact, `19 #as Price` is 19.00. Between two types with different steps it is the same: the value is kept, and decimals that don't fit are removed. If the value is too large for the new type then it is a error, or the program stops.
- `#as` needs the same type of int. A float is converted with a calculation: `i64_from_f64(value * 100.0) #as Price / 100`.
- The int has the same limits as always. A `int` with 9 decimals has room for about 9 billion.

### Differences from ada

```ada
type Degrees is range 0 .. 360;
type Hues is (Red, Green, Blue, Purple, Yellow);
type Degrees_Wrap is mod 360;
type Real_Angles is digits 3 range 0.0 .. 360.0;
type Fixed_Angles is delta 0.01 digits 5 range 0.0 .. 360.0;
```

- `Hues` is a regular `enum`, see {{<link "Support both open and closed enum structures.md">}}.
- There is nothing like `digits`, `f32` and `f64` are the only sizes of floats.
- A `subtype` in ada can be mixed with the type it is made from. That would be a `alias` with a range, but then `Array<Positive>` would be the same type as `Array<int>` and nothing would check the values in it.

The ada examples are from https://learnxinyminutes.com/ada/_index.md

### See also
* {{<link "Strong typedefs.md">}}
* {{<link "Division operators.md">}}
