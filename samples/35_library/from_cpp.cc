// The library is also a regular C++ library
#include <iostream>

#include "shapes__shapes.hpp"


int
main()
{
    std::cout << "the area is " << cz_shapes__shapes::area(cz_shapes__shapes::Circle{2.0}) << "\n";
}
