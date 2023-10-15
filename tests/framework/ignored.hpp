#pragma once

#include <ostream>  //  std::ostream

struct Ignored {};

std::ostream& operator<<(std::ostream &os, const Ignored &);
