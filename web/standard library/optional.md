---
title: 'optional'
summary: 'A value that could be missing.'
---

A value that could be missing.

{{< api-list title="Types" >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <a class="nf" href="#optional-1">Optional</a>&lt;T&gt;: <a href="{{< relref "nullish.md" >}}#nullish-1">Nullish</a>{{< /api-code >}}
{{< api-text >}}
A value that could be missing.
{{< /api-text >}}
{{< /api-entry >}}
{{< /api-list >}}

## Types in detail

{{< api-item id="optional-1" name="Optional" >}}
{{< api-code >}}<span class="k">struct</span> <span class="nf">Optional</span>&lt;T&gt;: <a href="{{< relref "nullish.md" >}}#nullish-1">Nullish</a>
&#123;
    data: <span class="k">enum</span> <span class="k">union</span> &#123; None &#123;}, Value &#123; value: T } };
}{{< /api-code >}}
{{< api-text >}}
A value that could be missing. The value can only be used after checking that it exists, and the compiler knows about that check.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Parameters{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<code>T</code>{{< /api-name >}}
{{< api-text >}}
the type of the value
{{< /api-text >}}
{{< /api-row >}}
{{< /api-section >}}
{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">let</span> name = <a href="#optional-1">Optional</a>.of(<span class="s">&#34;a&#34;</span>);
<span class="k">if</span>(name.has_value()) &#123; <span class="k">#assert</span> name.get() == <span class="s">&#34;a&#34;</span>; }
<span class="k">#assert</span> (name ?? <span class="s">&#34;b&#34;</span>) == <span class="s">&#34;a&#34;</span>;
<span class="k">#assert</span> <a href="#optional-1">Optional</a>&lt;int&gt;.none().get_or(<span class="m">3</span>) == <span class="m">3</span>;{{< /api-code >}}
{{< /api-section >}}
{{< api-item id="optionalnone" name="Optional.none" >}}
{{< api-code >}}<span class="k">static</span> <span class="k">func</span> <span class="nf">none</span>(): <a href="#optional-1">Optional</a>&lt;T&gt;{{< /api-code >}}
{{< api-text >}}
Without a value. The type needs to be written, like in `Optional<int>.none()`.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="optionalof" name="Optional.of" >}}
{{< api-code >}}<span class="k">static</span> <span class="k">func</span> <span class="nf">of</span>(move value: T): <a href="#optional-1">Optional</a>&lt;T&gt;{{< /api-code >}}
{{< api-text >}}
With a value.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="optionalhas_value" name="Optional.has_value" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">has_value</span>(): bool
    <span class="k">#imply_result</span>(<span class="k">return</span> == <span class="k">true</span> =&gt; has == <span class="k">true</span>){{< /api-code >}}
{{< /api-item >}}
{{< api-item id="optionalget" name="Optional.get" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">get</span>(): <span class="k">#auto</span>
    <span class="k">#imply_require</span>(has == <span class="k">true</span>){{< /api-code >}}
{{< api-text >}}
Can only be called if it is known that there is a value. For a `Optional<int&>` this is a `int*`, so the Optional still
owns the value.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="optionalget_or" name="Optional.get_or" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">get_or</span>(other: T): <span class="k">#auto</span>{{< /api-code >}}
{{< api-text >}}
The value, or the other one if it is missing.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="optionalset" name="Optional.set" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">set</span>(value: T)
    <span class="k">#imply_after</span>(has == <span class="k">true</span>){{< /api-code >}}
{{< api-text >}}
`get` can be called directly after this.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="optionalclear" name="Optional.clear" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">clear</span>()
    <span class="k">#imply_after</span>(has == <span class="k">false</span>){{< /api-code >}}
{{< /api-item >}}
{{< /api-item >}}
