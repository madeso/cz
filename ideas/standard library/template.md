---
title: 'template'
summary: 'What a t-string is, like `t"hello {name:>10}"`.'
---

What a t-string is, like `t"hello {name:>10}"`.

The function that gets it decides what to do with the values, so it can escape them or send them separately.

{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">let</span> name = <span class="s">&#34;world&#34;</span>;
<span class="k">let</span> hello = <span class="s">t&#34;</span><span class="s">hello </span>&#123;name:<span class="s">&gt;10</span>}<span class="s">!</span><span class="s">&#34;</span>;
<span class="k">#assert</span> hello.strings[<span class="m">0</span>] == <span class="s">&#34;hello &#34;</span> &amp;&amp; hello.strings[<span class="m">1</span>] == <span class="s">&#34;!&#34;</span>;
<span class="k">#assert</span> hello.values[<span class="m">0</span>].expression == <span class="s">&#34;name&#34;</span>;
<span class="k">#assert</span> hello.values[<span class="m">0</span>].format == <span class="s">&#34;&gt;10&#34;</span>;{{< /api-code >}}
{{< /api-section >}}
{{< api-list title="Types" >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <a class="nf" href="#interpolation">Interpolation</a>{{< /api-code >}}
{{< api-text >}}
A value and how it was written.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <a class="nf" href="#template-1">Template</a>{{< /api-code >}}
{{< api-text >}}
All of the string.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">enum</span> <span class="k">union</span> <a class="nf" href="#templatevalue">TemplateValue</a>{{< /api-code >}}
{{< api-text >}}
A value in a t-string.
{{< /api-text >}}
{{< /api-entry >}}
{{< /api-list >}}

## Types in detail

{{< api-item id="interpolation" name="Interpolation" >}}
{{< api-code >}}<span class="k">struct</span> <span class="nf">Interpolation</span>
&#123;
    value: <a href="#templatevalue">TemplateValue</a>;
    expression: string;
    format: string;
}{{< /api-code >}}
{{< api-text >}}
A value and how it was written.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Fields{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<code>expression: string</code>{{< /api-name >}}
{{< api-text >}}
How the value was written, `name`.
{{< /api-text >}}
{{< /api-row >}}
{{< api-row >}}{{< api-name >}}<code>format: string</code>{{< /api-name >}}
{{< api-text >}}
What is after the :, `>10`.
{{< /api-text >}}
{{< /api-row >}}
{{< /api-section >}}
{{< /api-item >}}
{{< api-item id="template-1" name="Template" >}}
{{< api-code >}}<span class="k">struct</span> <span class="nf">Template</span>
&#123;
    strings: <a href="{{< relref "array.md" >}}#array-1">Array</a>&lt;string&gt;;
    values: <a href="{{< relref "array.md" >}}#array-1">Array</a>&lt;<a href="#interpolation">Interpolation</a>&gt;;
}{{< /api-code >}}
{{< api-text >}}
All of the string.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Fields{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<code>strings: <a href="{{< relref "array.md" >}}#array-1">Array</a>&lt;string&gt;</code>{{< /api-name >}}
{{< api-text >}}
What is around the values, so there is always one more of these.
{{< /api-text >}}
{{< /api-row >}}
{{< /api-section >}}
{{< /api-item >}}
{{< api-item id="templatevalue" name="TemplateValue" >}}
{{< api-code >}}<span class="k">enum</span> <span class="k">union</span> <span class="nf">TemplateValue</span>
&#123;
    Int &#123; value: i64 },
    UInt &#123; value: u64 },
    F32 &#123; value: f32 },
    F64 &#123; value: f64 },
    Bool &#123; value: bool },
    String &#123; value: string }
}{{< /api-code >}}
{{< api-text >}}
A value in a t-string.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Variants{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<code>Int &#123; value: i64 }</code>{{< /api-name >}}
{{< api-text >}}
All of the signed ones.
{{< /api-text >}}
{{< /api-row >}}
{{< api-row >}}{{< api-name >}}<code>UInt &#123; value: u64 }</code>{{< /api-name >}}
{{< api-text >}}
All of the unsigned ones.
{{< /api-text >}}
{{< /api-row >}}
{{< /api-section >}}
{{< /api-item >}}
