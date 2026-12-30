---
title: 'Automatic test discovery'
summary: '`file.cz` is tested in `file.test.cz`'
tags:
    - test
---

Automatic test discovery (`file.cz` is tested in `file.test.cz`) and catch2 like tests are really nice. Can we support that without overloads and current features?

The tests are implemented as {{<link "built in test framework.md">}}, in the same file as the code or in any other file in the project. So `file.test.cz` works too, it is a regular file that starts with `from "./file" import ...`. But it can only test what is exported.
