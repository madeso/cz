---
title: 'convert'
summary: 'Conversions between the built in types.'
---

Conversions between the built in types.

Converting a number to a type where it doesn't fit works like `static_cast` in C++.

{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">#assert</span> <a href="#string_from_int">string_from_int</a>(<span class="m">12</span>) + <a href="#string_from_bool">string_from_bool</a>(<span class="k">true</span>) == <span class="s">&#34;12true&#34;</span>;
<span class="k">#assert</span> <a href="#u8_from_i32">u8_from_i32</a>(<span class="m">257</span>) == <span class="m">1</span>;{{< /api-code >}}
{{< /api-section >}}
{{< api-list title="Functions" >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#string_from_i8">string_from_i8</a>(value: i8): string{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#string_from_i16">string_from_i16</a>(value: i16): string{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#string_from_i32">string_from_i32</a>(value: i32): string{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#string_from_i64">string_from_i64</a>(value: i64): string{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#string_from_u8">string_from_u8</a>(value: u8): string{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#string_from_u16">string_from_u16</a>(value: u16): string{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#string_from_u32">string_from_u32</a>(value: u32): string{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#string_from_u64">string_from_u64</a>(value: u64): string{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#string_from_f32">string_from_f32</a>(value: f32): string{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#string_from_f64">string_from_f64</a>(value: f64): string{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#string_from_int">string_from_int</a>(value: int): string{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#string_from_uint">string_from_uint</a>(value: uint): string{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#string_from_float">string_from_float</a>(value: float): string{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#string_from_bool">string_from_bool</a>(value: bool): string{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i8_from_i16">i8_from_i16</a>(value: i16): i8{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i8_from_i32">i8_from_i32</a>(value: i32): i8{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i8_from_i64">i8_from_i64</a>(value: i64): i8{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i8_from_u8">i8_from_u8</a>(value: u8): i8{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i8_from_u16">i8_from_u16</a>(value: u16): i8{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i8_from_u32">i8_from_u32</a>(value: u32): i8{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i8_from_u64">i8_from_u64</a>(value: u64): i8{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i8_from_f32">i8_from_f32</a>(value: f32): i8{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i8_from_f64">i8_from_f64</a>(value: f64): i8{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i16_from_i8">i16_from_i8</a>(value: i8): i16{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i16_from_i32">i16_from_i32</a>(value: i32): i16{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i16_from_i64">i16_from_i64</a>(value: i64): i16{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i16_from_u8">i16_from_u8</a>(value: u8): i16{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i16_from_u16">i16_from_u16</a>(value: u16): i16{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i16_from_u32">i16_from_u32</a>(value: u32): i16{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i16_from_u64">i16_from_u64</a>(value: u64): i16{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i16_from_f32">i16_from_f32</a>(value: f32): i16{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i16_from_f64">i16_from_f64</a>(value: f64): i16{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i32_from_i8">i32_from_i8</a>(value: i8): i32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i32_from_i16">i32_from_i16</a>(value: i16): i32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i32_from_i64">i32_from_i64</a>(value: i64): i32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i32_from_u8">i32_from_u8</a>(value: u8): i32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i32_from_u16">i32_from_u16</a>(value: u16): i32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i32_from_u32">i32_from_u32</a>(value: u32): i32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i32_from_u64">i32_from_u64</a>(value: u64): i32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i32_from_f32">i32_from_f32</a>(value: f32): i32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i32_from_f64">i32_from_f64</a>(value: f64): i32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i64_from_i8">i64_from_i8</a>(value: i8): i64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i64_from_i16">i64_from_i16</a>(value: i16): i64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i64_from_i32">i64_from_i32</a>(value: i32): i64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i64_from_u8">i64_from_u8</a>(value: u8): i64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i64_from_u16">i64_from_u16</a>(value: u16): i64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i64_from_u32">i64_from_u32</a>(value: u32): i64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i64_from_u64">i64_from_u64</a>(value: u64): i64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i64_from_f32">i64_from_f32</a>(value: f32): i64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#i64_from_f64">i64_from_f64</a>(value: f64): i64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u8_from_i8">u8_from_i8</a>(value: i8): u8{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u8_from_i16">u8_from_i16</a>(value: i16): u8{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u8_from_i32">u8_from_i32</a>(value: i32): u8{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u8_from_i64">u8_from_i64</a>(value: i64): u8{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u8_from_u16">u8_from_u16</a>(value: u16): u8{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u8_from_u32">u8_from_u32</a>(value: u32): u8{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u8_from_u64">u8_from_u64</a>(value: u64): u8{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u8_from_f32">u8_from_f32</a>(value: f32): u8{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u8_from_f64">u8_from_f64</a>(value: f64): u8{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u16_from_i8">u16_from_i8</a>(value: i8): u16{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u16_from_i16">u16_from_i16</a>(value: i16): u16{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u16_from_i32">u16_from_i32</a>(value: i32): u16{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u16_from_i64">u16_from_i64</a>(value: i64): u16{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u16_from_u8">u16_from_u8</a>(value: u8): u16{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u16_from_u32">u16_from_u32</a>(value: u32): u16{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u16_from_u64">u16_from_u64</a>(value: u64): u16{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u16_from_f32">u16_from_f32</a>(value: f32): u16{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u16_from_f64">u16_from_f64</a>(value: f64): u16{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u32_from_i8">u32_from_i8</a>(value: i8): u32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u32_from_i16">u32_from_i16</a>(value: i16): u32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u32_from_i32">u32_from_i32</a>(value: i32): u32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u32_from_i64">u32_from_i64</a>(value: i64): u32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u32_from_u8">u32_from_u8</a>(value: u8): u32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u32_from_u16">u32_from_u16</a>(value: u16): u32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u32_from_u64">u32_from_u64</a>(value: u64): u32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u32_from_f32">u32_from_f32</a>(value: f32): u32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u32_from_f64">u32_from_f64</a>(value: f64): u32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u64_from_i8">u64_from_i8</a>(value: i8): u64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u64_from_i16">u64_from_i16</a>(value: i16): u64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u64_from_i32">u64_from_i32</a>(value: i32): u64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u64_from_i64">u64_from_i64</a>(value: i64): u64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u64_from_u8">u64_from_u8</a>(value: u8): u64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u64_from_u16">u64_from_u16</a>(value: u16): u64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u64_from_u32">u64_from_u32</a>(value: u32): u64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u64_from_f32">u64_from_f32</a>(value: f32): u64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#u64_from_f64">u64_from_f64</a>(value: f64): u64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#f32_from_i8">f32_from_i8</a>(value: i8): f32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#f32_from_i16">f32_from_i16</a>(value: i16): f32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#f32_from_i32">f32_from_i32</a>(value: i32): f32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#f32_from_i64">f32_from_i64</a>(value: i64): f32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#f32_from_u8">f32_from_u8</a>(value: u8): f32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#f32_from_u16">f32_from_u16</a>(value: u16): f32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#f32_from_u32">f32_from_u32</a>(value: u32): f32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#f32_from_u64">f32_from_u64</a>(value: u64): f32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#f32_from_f64">f32_from_f64</a>(value: f64): f32{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#f64_from_i8">f64_from_i8</a>(value: i8): f64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#f64_from_i16">f64_from_i16</a>(value: i16): f64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#f64_from_i32">f64_from_i32</a>(value: i32): f64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#f64_from_i64">f64_from_i64</a>(value: i64): f64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#f64_from_u8">f64_from_u8</a>(value: u8): f64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#f64_from_u16">f64_from_u16</a>(value: u16): f64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#f64_from_u32">f64_from_u32</a>(value: u32): f64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#f64_from_u64">f64_from_u64</a>(value: u64): f64{{< /api-code >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#f64_from_f32">f64_from_f32</a>(value: f32): f64{{< /api-code >}}
{{< /api-entry >}}
{{< /api-list >}}

## Functions in detail

{{< api-item id="string_from_i8" name="string_from_i8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">string_from_i8</span>(value: i8): string{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="string_from_i16" name="string_from_i16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">string_from_i16</span>(value: i16): string{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="string_from_i32" name="string_from_i32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">string_from_i32</span>(value: i32): string{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="string_from_i64" name="string_from_i64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">string_from_i64</span>(value: i64): string{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="string_from_u8" name="string_from_u8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">string_from_u8</span>(value: u8): string{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="string_from_u16" name="string_from_u16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">string_from_u16</span>(value: u16): string{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="string_from_u32" name="string_from_u32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">string_from_u32</span>(value: u32): string{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="string_from_u64" name="string_from_u64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">string_from_u64</span>(value: u64): string{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="string_from_f32" name="string_from_f32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">string_from_f32</span>(value: f32): string{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="string_from_f64" name="string_from_f64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">string_from_f64</span>(value: f64): string{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="string_from_int" name="string_from_int" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">string_from_int</span>(value: int): string{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="string_from_uint" name="string_from_uint" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">string_from_uint</span>(value: uint): string{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="string_from_float" name="string_from_float" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">string_from_float</span>(value: float): string{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="string_from_bool" name="string_from_bool" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">string_from_bool</span>(value: bool): string{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i8_from_i16" name="i8_from_i16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i8_from_i16</span>(value: i16): i8{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i8_from_i32" name="i8_from_i32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i8_from_i32</span>(value: i32): i8{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i8_from_i64" name="i8_from_i64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i8_from_i64</span>(value: i64): i8{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i8_from_u8" name="i8_from_u8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i8_from_u8</span>(value: u8): i8{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i8_from_u16" name="i8_from_u16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i8_from_u16</span>(value: u16): i8{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i8_from_u32" name="i8_from_u32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i8_from_u32</span>(value: u32): i8{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i8_from_u64" name="i8_from_u64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i8_from_u64</span>(value: u64): i8{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i8_from_f32" name="i8_from_f32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i8_from_f32</span>(value: f32): i8{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i8_from_f64" name="i8_from_f64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i8_from_f64</span>(value: f64): i8{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i16_from_i8" name="i16_from_i8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i16_from_i8</span>(value: i8): i16{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i16_from_i32" name="i16_from_i32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i16_from_i32</span>(value: i32): i16{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i16_from_i64" name="i16_from_i64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i16_from_i64</span>(value: i64): i16{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i16_from_u8" name="i16_from_u8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i16_from_u8</span>(value: u8): i16{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i16_from_u16" name="i16_from_u16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i16_from_u16</span>(value: u16): i16{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i16_from_u32" name="i16_from_u32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i16_from_u32</span>(value: u32): i16{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i16_from_u64" name="i16_from_u64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i16_from_u64</span>(value: u64): i16{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i16_from_f32" name="i16_from_f32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i16_from_f32</span>(value: f32): i16{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i16_from_f64" name="i16_from_f64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i16_from_f64</span>(value: f64): i16{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i32_from_i8" name="i32_from_i8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i32_from_i8</span>(value: i8): i32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i32_from_i16" name="i32_from_i16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i32_from_i16</span>(value: i16): i32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i32_from_i64" name="i32_from_i64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i32_from_i64</span>(value: i64): i32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i32_from_u8" name="i32_from_u8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i32_from_u8</span>(value: u8): i32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i32_from_u16" name="i32_from_u16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i32_from_u16</span>(value: u16): i32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i32_from_u32" name="i32_from_u32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i32_from_u32</span>(value: u32): i32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i32_from_u64" name="i32_from_u64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i32_from_u64</span>(value: u64): i32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i32_from_f32" name="i32_from_f32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i32_from_f32</span>(value: f32): i32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i32_from_f64" name="i32_from_f64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i32_from_f64</span>(value: f64): i32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i64_from_i8" name="i64_from_i8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i64_from_i8</span>(value: i8): i64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i64_from_i16" name="i64_from_i16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i64_from_i16</span>(value: i16): i64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i64_from_i32" name="i64_from_i32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i64_from_i32</span>(value: i32): i64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i64_from_u8" name="i64_from_u8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i64_from_u8</span>(value: u8): i64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i64_from_u16" name="i64_from_u16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i64_from_u16</span>(value: u16): i64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i64_from_u32" name="i64_from_u32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i64_from_u32</span>(value: u32): i64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i64_from_u64" name="i64_from_u64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i64_from_u64</span>(value: u64): i64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i64_from_f32" name="i64_from_f32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i64_from_f32</span>(value: f32): i64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="i64_from_f64" name="i64_from_f64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">i64_from_f64</span>(value: f64): i64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u8_from_i8" name="u8_from_i8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u8_from_i8</span>(value: i8): u8{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u8_from_i16" name="u8_from_i16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u8_from_i16</span>(value: i16): u8{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u8_from_i32" name="u8_from_i32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u8_from_i32</span>(value: i32): u8{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u8_from_i64" name="u8_from_i64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u8_from_i64</span>(value: i64): u8{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u8_from_u16" name="u8_from_u16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u8_from_u16</span>(value: u16): u8{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u8_from_u32" name="u8_from_u32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u8_from_u32</span>(value: u32): u8{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u8_from_u64" name="u8_from_u64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u8_from_u64</span>(value: u64): u8{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u8_from_f32" name="u8_from_f32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u8_from_f32</span>(value: f32): u8{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u8_from_f64" name="u8_from_f64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u8_from_f64</span>(value: f64): u8{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u16_from_i8" name="u16_from_i8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u16_from_i8</span>(value: i8): u16{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u16_from_i16" name="u16_from_i16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u16_from_i16</span>(value: i16): u16{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u16_from_i32" name="u16_from_i32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u16_from_i32</span>(value: i32): u16{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u16_from_i64" name="u16_from_i64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u16_from_i64</span>(value: i64): u16{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u16_from_u8" name="u16_from_u8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u16_from_u8</span>(value: u8): u16{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u16_from_u32" name="u16_from_u32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u16_from_u32</span>(value: u32): u16{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u16_from_u64" name="u16_from_u64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u16_from_u64</span>(value: u64): u16{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u16_from_f32" name="u16_from_f32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u16_from_f32</span>(value: f32): u16{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u16_from_f64" name="u16_from_f64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u16_from_f64</span>(value: f64): u16{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u32_from_i8" name="u32_from_i8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u32_from_i8</span>(value: i8): u32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u32_from_i16" name="u32_from_i16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u32_from_i16</span>(value: i16): u32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u32_from_i32" name="u32_from_i32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u32_from_i32</span>(value: i32): u32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u32_from_i64" name="u32_from_i64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u32_from_i64</span>(value: i64): u32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u32_from_u8" name="u32_from_u8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u32_from_u8</span>(value: u8): u32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u32_from_u16" name="u32_from_u16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u32_from_u16</span>(value: u16): u32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u32_from_u64" name="u32_from_u64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u32_from_u64</span>(value: u64): u32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u32_from_f32" name="u32_from_f32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u32_from_f32</span>(value: f32): u32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u32_from_f64" name="u32_from_f64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u32_from_f64</span>(value: f64): u32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u64_from_i8" name="u64_from_i8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u64_from_i8</span>(value: i8): u64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u64_from_i16" name="u64_from_i16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u64_from_i16</span>(value: i16): u64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u64_from_i32" name="u64_from_i32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u64_from_i32</span>(value: i32): u64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u64_from_i64" name="u64_from_i64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u64_from_i64</span>(value: i64): u64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u64_from_u8" name="u64_from_u8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u64_from_u8</span>(value: u8): u64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u64_from_u16" name="u64_from_u16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u64_from_u16</span>(value: u16): u64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u64_from_u32" name="u64_from_u32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u64_from_u32</span>(value: u32): u64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u64_from_f32" name="u64_from_f32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u64_from_f32</span>(value: f32): u64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="u64_from_f64" name="u64_from_f64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">u64_from_f64</span>(value: f64): u64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="f32_from_i8" name="f32_from_i8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">f32_from_i8</span>(value: i8): f32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="f32_from_i16" name="f32_from_i16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">f32_from_i16</span>(value: i16): f32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="f32_from_i32" name="f32_from_i32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">f32_from_i32</span>(value: i32): f32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="f32_from_i64" name="f32_from_i64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">f32_from_i64</span>(value: i64): f32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="f32_from_u8" name="f32_from_u8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">f32_from_u8</span>(value: u8): f32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="f32_from_u16" name="f32_from_u16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">f32_from_u16</span>(value: u16): f32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="f32_from_u32" name="f32_from_u32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">f32_from_u32</span>(value: u32): f32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="f32_from_u64" name="f32_from_u64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">f32_from_u64</span>(value: u64): f32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="f32_from_f64" name="f32_from_f64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">f32_from_f64</span>(value: f64): f32{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="f64_from_i8" name="f64_from_i8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">f64_from_i8</span>(value: i8): f64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="f64_from_i16" name="f64_from_i16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">f64_from_i16</span>(value: i16): f64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="f64_from_i32" name="f64_from_i32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">f64_from_i32</span>(value: i32): f64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="f64_from_i64" name="f64_from_i64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">f64_from_i64</span>(value: i64): f64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="f64_from_u8" name="f64_from_u8" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">f64_from_u8</span>(value: u8): f64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="f64_from_u16" name="f64_from_u16" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">f64_from_u16</span>(value: u16): f64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="f64_from_u32" name="f64_from_u32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">f64_from_u32</span>(value: u32): f64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="f64_from_u64" name="f64_from_u64" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">f64_from_u64</span>(value: u64): f64{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="f64_from_f32" name="f64_from_f32" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">f64_from_f32</span>(value: f32): f64{{< /api-code >}}
{{< /api-item >}}
