#include "zg/domain/ids.hpp"

#include <cctype>

namespace zg::domain {

bool is_valid_id(const std::string& s) {
    if (s.empty()) {
        return false;
    }
    // Leading whitespace check
    if (std::isspace(static_cast<unsigned char>(s.front())) != 0) {
        return false;
    }
    // Trailing whitespace check
    if (std::isspace(static_cast<unsigned char>(s.back())) != 0) {
        return false;
    }
    return true;
}

} // namespace zg::domain
