---
title: 'Macros'
summary: 'Generate code with `@name { }`'
weight: 65
---

A macro generates code. The name starts with `@`, and a call is always a statement. The code in the macro runs while compiling, and `#emit` is what generates code. In it, `#(x)` inserts something from the macro:

```c
#define @repeat(times: int, #body body: Body): Body
{
    for(var i = 0; i < times; i += 1)
    {
        #emit { print("time " + string_from_int(#(i)) + "\n"); }
        #emit(body);
    }
}

proc cheer()
{
    @repeat(3) { print("hurray\n"); }
}
```

The loop is gone in the generated code, there are just three copies. If `for` is in `#emit` then the loop is generated instead.

## Parameters

A parameter is `int`, `bool` or `string` for something that's known while compiling, `Ident` for a name, `Expression` or `Expression<T>` for any code that has a value, and `#body x: Body` for the block after the call. There can also be more than one block:

```c
#define @choose(condition: Expression<bool>, #body body: { yes: Body, no: Body }): Body
{
    #emit { if(#(condition)) { #(body.yes); } else { #(body.no); } }
}

// the caller decides the name of the variable
#define @half(name: Ident, value: Expression<int>): Body
{
    #emit { let #(name) = #(value) ./ 2; }
}

proc parameters(n: int)
{
    @half(half, n + 1);
    @choose(half > 10)
    {
        yes: { print("large\n"); },
        no: { print("small\n"); }
    }
    @half(other, "text"); // error
}
```

## Names

A name belongs to where it was written, so a macro can't break your code by using the same names as you. The macro can use everything in its own file, and you don't have to import that:

```c
const step: int = 2;

#define @double(x: Expression<int>, #body body: Body): Body
{
    #emit { let total = #(x) * step; print(string_from_int(total)); #(body); }
}

proc names()
{
    let total = 5;
    @double(total) { print(string_from_int(total)); } // prints 10 and 5
}
```

## Evaluated once

If an `Expression` could be evaluated more than once, then both the macro and the call have to say `#many`:

```c
#define @while(#many condition: Expression<bool>, #body body: Body): Body
{
    #emit { while(true) { if(!#(condition)) { break; } #(body); } }
}

proc count()
{
    var n = 0;
    @while(#many n < 3) { n += 1; }
    @while(n < 6) { n += 1; } // error
}
```

## Changing a argument

A macro that changes a argument needs `mut` in both places, just like a function:

```c
#define @swap(#many mut a: Expression, #many mut b: Expression): Body
{
    #emit { let old = #(a); #(a) = #(b); #(b) = old; }
}

proc swapping()
{
    var a = 1;
    var b = 2;
    @swap(#many mut a, #many mut b);
    @swap(#many a, #many mut b); // error
    print(string_from_int(a)); // 2
}
```

## Ignored code

A macro can ignore a body or a argument. Nothing is generated for it, but what it uses isn't reported as unused:

```c
const is_debug: bool = false;

#define @only_in_debug(is_enabled: bool, #body body: Body): Body
{
    if(is_enabled) { #emit(body); }
}

proc debugging()
{
    let message = "hello";
    @only_in_debug(is_debug) { print(message); }
}
```

## return, break and commands

`return` in a body returns from your function. `break` and `continue` are for the loop that the macro has around the body, and it's a error if there is none.

A macro can also add commands to a body. They are used with a `@` too, and could change what `break` and `continue` do:

```c
#define @count_to(name: Ident, end: Expression<int>, #body body: Body): Body
{
    #emit
    {
        let last = #(end);
        var index = 0;
        while(index < last)
        {
            index += 1;
            let #(name) = index;
            #(body, commands: { skip(steps: Expression<int>): { index += #(steps); continue; } });
        }
    }
}

proc commands()
{
    @count_to(i, 10)
    {
        if(i == 2) { @skip(5); }
        if(i == 9) { break; }
        print(string_from_int(i)); // 1, 8
    }
}
```

Read more in {{<link "features/Macros changes.md">}}.
