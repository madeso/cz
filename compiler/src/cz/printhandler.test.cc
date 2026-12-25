#include "catch2/catch_test_macros.hpp"
#include "catchy/stringeq.h"

#include "cz/printhandler.h"

using namespace catchy;


namespace
{
    struct CollectLines : cz::PrintHandler
    {
        std::vector<std::string> lines;

        void
        on_line(std::string_view line) override
        {
            lines.emplace_back(line);
        }
    };

    std::vector<std::string>
    print_error(const std::string& source, std::size_t start, std::size_t end)
    {
        CollectLines print;
        print.on_error({std::make_shared<cz::Source>("main.cz", source), start, end}, "wrong");
        return print.lines;
    }
}


TEST_CASE("print error", "[print]")
{
    CHECK(StringEq(print_error("a\nbcd e", 3, 5), {"main.cz:2:2: error: wrong", "   2 | bcd e", "        ^^"}));

    // windows line endings and tabs
    CHECK(StringEq(print_error("a\r\n\tb\r\n", 4, 5), {"main.cz:2:2: error: wrong", "   2 | \tb", "       \t^"}));

    // many lines, only the first is shown
    CHECK(StringEq(print_error("abc\ndef", 1, 6), {"main.cz:1:2: error: wrong", "   1 | abc", "        ^^"}));

    // end of file
    CHECK(StringEq(print_error("ab\n", 3, 3), {"main.cz:2:1: error: wrong", "   2 | ", "       ^"}));
    CHECK(StringEq(print_error("", 0, 0), {"main.cz:1:1: error: wrong", "   1 | ", "       ^"}));
}
