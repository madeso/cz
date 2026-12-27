---
title: 'memory'
summary: 'Owning pointers.'
---

Owning pointers. They can be moved but not copied, and nothing is freed automatically.

{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">var</span> number = <a href="#new">new</a>(<span class="m">3</span>);
*number += <span class="m">1</span>;
<span class="k">#assert</span> *number == <span class="m">4</span>;
<a href="#free">free</a>(move number);{{< /api-code >}}
{{< /api-section >}}
{{< api-list title="Functions" >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#new">new</a>&lt;T&gt;(move value: T): T&amp;{{< /api-code >}}
{{< api-text >}}
Move a value to the heap.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#free">free</a>&lt;T&gt;(move pointer: T&amp;?){{< /api-code >}}
{{< api-text >}}
Free what the pointer points to, that can't own anything itself.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">proc</span> <a class="nf" href="#take">take</a>&lt;T&gt;(<span class="k">mut</span> pointer: T&amp;?): T&amp;?{{< /api-code >}}
{{< api-text >}}
Leave null in the pointer.
{{< /api-text >}}
{{< /api-entry >}}
{{< /api-list >}}

## Functions in detail

{{< api-item id="new" name="new" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">new</span>&lt;T&gt;(move value: T): T&amp;
    <span class="k">#imply_after</span>(*<span class="k">return</span> == value){{< /api-code >}}
{{< api-text >}}
Move a value to the heap.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Returns{{< /api-title >}}
{{< api-text >}}
the only owner of the value, that has to be moved somewhere or given to `free`
{{< /api-text >}}
{{< /api-section >}}
{{< /api-item >}}
{{< api-item id="free" name="free" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">free</span>&lt;T&gt;(move pointer: T&amp;?){{< /api-code >}}
{{< api-text >}}
Free what the pointer points to, that can't own anything itself. Does nothing if it is null.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="take" name="take" >}}
{{< api-code >}}<span class="k">proc</span> <span class="nf">take</span>&lt;T&gt;(<span class="k">mut</span> pointer: T&amp;?): T&amp;?
    <span class="k">#imply_after</span>(pointer == <span class="k">null</span>){{< /api-code >}}
{{< api-text >}}
Leave null in the pointer. This is how to move something that is in a struct.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Returns{{< /api-title >}}
{{< api-text >}}
what the pointer was before
{{< /api-text >}}
{{< /api-section >}}
{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">struct</span> Node &#123; value: int&amp;?; }

<span class="k">var</span> node = Node&#123;value: <a href="#new">new</a>(<span class="m">1</span>)};
<span class="k">let</span> value = <a href="#take">take</a>(<span class="k">mut</span> node.value);
<span class="k">#assert</span> node.value == <span class="k">null</span>;
<span class="k">#assert</span> value != <span class="k">null</span> &amp;&amp; *value == <span class="m">1</span>;
<a href="#free">free</a>(move value);
<a href="#free">free</a>(move node.value);{{< /api-code >}}
{{< /api-section >}}
{{< /api-item >}}
