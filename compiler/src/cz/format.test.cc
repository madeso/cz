#include "catch2/catch_test_macros.hpp"
#include "catchy/stringeq.h"

#include <fmt/format.h>

#include "cz/format.h"
#include "cz/ints.h"
#include "cz/test.h"

using namespace catchy;


namespace
{
    std::string
    find_error(const std::string& format, cz::TypeKind kind)
    {
        const auto parsed = cz::parse_format(format);
        return parsed.error.empty() ? cz::find_format_error(parsed.spec, cz::type_from_kind(kind)) : parsed.error;
    }

    template<typename T>
    bool
    is_ok_in_fmt(const std::string& format, const T& value)
    {
        try
        {
            const auto width = 3;
            const auto unused = fmt::vformat("{:" + format + "}", fmt::make_format_args(value, width, width));
            return true;
        }
        catch(const fmt::format_error&)
        {
            return false;
        }
    }

    /// Only returns the ones where we and libfmt don't agree
    std::vector<std::string>
    compare_with_fmt(const std::string& format)
    {
        std::vector<std::string> ret;
        const auto add = [&](cz::TypeKind kind, bool is_ok)
        {
            const auto error = find_error(format, kind);
            if(error.empty() != is_ok)
            {
                ret.emplace_back(fmt::format("'{}' for {}: {}", format, cz::type_from_kind(kind).to_string(), is_ok ? error : "should be a error"));
            }
        };
        add(cz::TypeKind::i32, is_ok_in_fmt(format, std::int32_t{65}));
        add(cz::TypeKind::i64, is_ok_in_fmt(format, cz::i64{65}));
        add(cz::TypeKind::i8, is_ok_in_fmt(format, std::int8_t{65}));
        add(cz::TypeKind::i16, is_ok_in_fmt(format, std::int16_t{65}));
        add(cz::TypeKind::u8, is_ok_in_fmt(format, std::uint8_t{65}));
        add(cz::TypeKind::u16, is_ok_in_fmt(format, std::uint16_t{65}));
        add(cz::TypeKind::u32, is_ok_in_fmt(format, std::uint32_t{65}));
        add(cz::TypeKind::u64, is_ok_in_fmt(format, cz::u64{65}));
        add(cz::TypeKind::f32, is_ok_in_fmt(format, 1.5f));
        add(cz::TypeKind::f64, is_ok_in_fmt(format, 1.5));
        add(cz::TypeKind::boolean, is_ok_in_fmt(format, true));
        add(cz::TypeKind::string, is_ok_in_fmt(format, std::string{"abc"}));
        return ret;
    }
}


TEST_CASE("format is the same as in libfmt", "[format]")
{
    // everything with up to 3 of these
    const std::vector<std::string> parts =
    {
        "", "<", ">", "^", "+", "-", " ", "#", "0", "1", "12", ".", ".2", "{}", ".{}", "L", "*", "\xc3\xa5", "%", ",", "!", "n", "{",
        "a", "A", "b", "B", "c", "d", "e", "E", "f", "F", "g", "G", "o", "p", "s", "x", "X", "?"
    };
    std::vector<std::string> different;
    for(const auto& first: parts)
    {
        for(const auto& second: parts)
        {
            for(const auto& third: {"", "<", "0", "5", ".1", "{}", "L", "d", "f", "s", "z"})
            {
                const auto found = compare_with_fmt(first + second + third);
                different.insert(different.end(), found.begin(), found.end());
            }
        }
    }
    for(const auto* format: {"*<+#012.3Lf", "*<+#012Lx", "\xe2\x82\xac^10.2s", "\xf0\x9f\x98\x80>5", "<<5", "+<5", "0<5", "{}.{}", ">{}.{}f", "05d", "005", "#010b", "99999999999", ".99999999999f", "2147483648", ".5L", "L.5", "5+", "+ 5", "<5<", "dd", "\xc3"})
    {
        const auto found = compare_with_fmt(format);
        different.insert(different.end(), found.begin(), found.end());
    }
    CHECK(StringEq(different, {}));
}
