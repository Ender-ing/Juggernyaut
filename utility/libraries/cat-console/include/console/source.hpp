/**
 * @brief
 * Manage file printing
**/

#pragma once

#include "common/headers.hpp"
#include "../../dynamic.hpp" // JUG_CAT_CONSOLE_API

namespace Console {
    namespace Source {
        using RangeExtractor = std::function<bool(
            const std::string &path,
            size_t startLine,
            size_t endLine,
            bool &paddedStart,
            std::string &outFrame)>;

        extern JUG_CAT_CONSOLE_API void setRangeExtractor(RangeExtractor extractor) ;
        extern JUG_CAT_CONSOLE_API void clearRangeExtractor() noexcept ;

        extern JUG_CAT_CONSOLE_API std::string extractRange(
            const std::string &path,
            size_t startLine,
            size_t endLine,
            bool &paddedStart) ;
    }
}
