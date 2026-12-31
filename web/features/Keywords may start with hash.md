---
title: 'Keywords may start with #'
summary: 'Looks like the preprocessor'
tags:
    - hash-keywords
    - keywords
---
This means we can add new keywords without introducing conflicts

### Proof of concept

In the proof of concept compiler everything that starts with `#` is a potential keyword. Using one that doesn't exist is a error, so code can't depend on a name that later becomes a keyword:

```c
let #size = 1;
// error: Unknown keyword '#size', names starting with # are reserved for keywords
```

These exist so far:

- `#auto`, see {{<link "Functions may return anonymous structs.md">}}
- `#as` and `#base`, see {{<link "Strong typedefs.md">}}
- `#all`, see {{<link "no include files.md">}}
- `#assert`, `#doc`, `#module`, `#param`, `#return`, `#see` and `#example`, see {{<link "documentation-support.md">}}
- `#test`, `#section`, `#check`, `#check_false` and `#generate`, see {{<link "built in test framework.md">}}
- `#attribute`, see {{<link "Attributes.md">}}
- `#array` and `#dictionary`, see {{<link "built in types.md">}}
- `#bitset`, see {{<link "bitset.md">}}
- `#case` and `#values`, see {{<link "Support both open and closed enum structures.md">}}
- `#define`, `#emit`, `#body` and `#many`, see {{<link "Macros changes.md">}}
- `#range`, `#mod` and `#fixed`, see {{<link "Types with a range.md">}}
- `#overload`, see {{<link "Function overloads.md">}}
- `#embed`, see {{<link "embed keyword.md">}}
- `#extend`, see {{<link "extend keyword.md">}}
- `#undefined`, see {{<link "Default values in structs.md">}}
- `#imply_var`, `#imply_require`, `#imply_after` and `#imply_result`, see {{<link "state-hints.md">}}
