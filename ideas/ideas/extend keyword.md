---
title: 'Struct embedding'
summary: 'using the `#extend` keyword'
tags:
    - hash-keywords
    - for-types
    - keywords
---

Works like struct embedding in Golang

```c
struct Foo
{
    x: int;
}

struct Bar #extend Foo
{
   y: int;
}

let foo = Foo{x: 3};
var bar = Bar{...foo, y: 2}; // copy all variables from foo.
bar.x = bar.y;
```
