#include "round.h"

#include <cmath>


namespace sample
{


std::int64_t
round(double value)
{
    return static_cast<std::int64_t>(std::llround(value));
}


}
