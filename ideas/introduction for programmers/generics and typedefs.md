---
title: 'Generics and your own types'
summary: '`Pair<A, B>` and `type Meter = int;`'
weight: 40
---

## Generics

```c
struct Pair<A, B>
{
    first: A;
    second: B;

    func swap(): Pair<B, A> { return Pair<B, A>{first: this.second, second: this.first}; }
}

func pick<T>(a: T, or b: T, when use_a: bool): T { if(use_a) return a; return b; }

proc generics()
{
    let pair = Pair<int, string>{first: 1, second: "a"}.swap();
    print(pick(pair.first, or: "b", when: pair.second == 1));
}
```

The types are always written for structs and unions, and never for functions. Like templates in C++, the code is checked for each type that it is used with. See {{<link "generic types.md">}}.

## Your own types

`type` makes a new type that can't be mixed up with others, and `alias` is only another name:

```c
type Meter = int;
type Second = int;
alias Name = string;

proc typedefs()
{
    let length: Meter = 100;
    let time: Second = 20;
    let name: Name = "speed";
    print(name + string_from_int(length #as int / time #as int));
    _ = length + time; // error: not the same type
}
```

`#as` only changes what the type is called and never the value. `#as #base` is what the type was declared as. See {{<link "Strong typedefs.md">}}.

Next: {{<link "arrays and dictionaries.md">}}
