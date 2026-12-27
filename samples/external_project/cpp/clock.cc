#include "clock.h"

#include <chrono>


namespace external_project
{


std::int64_t
find_year()
{
    const auto today = std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now());
    return static_cast<int>(std::chrono::year_month_day{today}.year());
}


}
