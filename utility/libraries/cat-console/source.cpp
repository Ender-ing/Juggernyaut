/**
 * @brief
 * Manage file printing
**/

#include "include/console/source.hpp"

namespace Console {
    namespace Source {
        namespace Internal {
            static std::mutex extractorMtx;
            static RangeExtractor customExtractor = nullptr;
        }

        void setRangeExtractor(RangeExtractor extractor) {
            std::lock_guard<std::mutex> lock(Internal::extractorMtx);
            Internal::customExtractor = std::move(extractor);
        }
        void clearRangeExtractor() noexcept {
            std::lock_guard<std::mutex> lock(Internal::extractorMtx);
            Internal::customExtractor = nullptr;
        }

        std::string extractRange(const std::string &path, size_t startLine, size_t endLine, bool &paddedStart) {
            RangeExtractor hook;
            {
                std::lock_guard<std::mutex> lock(Internal::extractorMtx);
                hook = Internal::customExtractor;
            }

            std::string frame;
            if (hook != nullptr && hook(path, startLine, endLine, paddedStart, frame)) {
                return frame;
            }
            return "";
        }
    }
}
