// util.hpp

#pragma once

#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

namespace BonDriver_LinuxDVB {

namespace util {

void Trim(char **str, std::size_t *len);
void RTrim(char **str, std::size_t *len);
void Separate(const std::string& str, std::vector<std::string>& res);

} // namespace util

} // namespace BonDriver_LinuxDVB
