---
title: 'What the compiler knows'
summary: 'null, unions and state hints'
weight: 60
---

The compiler keeps track of what is known about unions, bools and pointers in each part of the code. Checking something is enough, there is nothing to unwrap:

```c
struct Door { height: int; }
enum union Exit { Open {}, Closed { door: int } }

func height_of(door: Door*?): int
{
    if(door == null) { return 0; }
    return door.height; // can't be null here
}

func number_of(exit: Exit): int
{
    if(exit == .Closed && exit.door > 0) { return exit.door; }
    return exit.door; // error: could be Open
}
```

What is known about a variable is forgotten when it changes.

## State hints

With hints a function can say what it needs, and what is true after it is called:

```c
struct Gate
{
    open: bool;

    proc mut unlock() #imply_after(open == true) { this.open = true; }
    func is_open(): bool #imply_result(return == true => open == true) { return this.open; }
    func enter(): int #imply_require(open == true) { return 1; }
}

proc gates()
{
    var gate = Gate{open: false};
    if(gate.is_open()) { _ = gate.enter(); }
    gate.unlock();
    _ = gate.enter();

    let other = Gate{open: false};
    _ = other.enter(); // error: it isn't known that open is true
}
```

| Hint | |
| --- | --- |
| `#imply_require` | has to be known before the function can be called |
| `#imply_after` | is always true after the call |
| `#imply_result` | is true if the function returned `true`, or `false` |
| `#imply_var` | a name for a condition, that can be used in other hints |

The first one is checked in each call, and the promises are checked in the function. This is how a `Optional<T>` can be a regular struct, it is in the module `optional` in the standard library. See {{<link "state-hints.md">}}.

Next: {{<link "modules and cpp.md">}}
