/**
 * @brief
 * Zero-overhead contiguous LIFO stack and segmented scratch buffer.
**/

#pragma once

#include "headers.hpp"

// C++ headers
#include <cassert>
#include <cstddef>
#include <type_traits>
#include <utility>

#include "utility.hpp"

namespace Common {
    // LIFO stack supporting O(1) ancestor lookback, segmented frame slicing, and warm-capacity trimming
    template <typename T>
    class Stack {
        private:
            std::vector<T> entries;

        public:
            constexpr Stack() noexcept = default;

            // Pre-reserve capacity
            constexpr explicit Stack(size_t initialCapacity) {
                this->entries.reserve(initialCapacity);
            }

            // Bulk-copy `init` in bottom-to-top order
            constexpr explicit Stack(std::span<const T> init)
                : entries(init.begin(), init.end()) {}

            constexpr void push(const T &value) {
                this->entries.push_back(value);
            }
            constexpr void push(T &&value) {
                this->entries.push_back(std::move(value));
            }
            template <typename... Args>
            constexpr T& emplace(Args&&... args) {
                return this->entries.emplace_back(std::forward<Args>(args)...);
            }

            // Discards the top element without copying it out.
            constexpr void pop() noexcept {
                assert(!this->entries.empty());
                this->entries.pop_back();
            }

            // Moves and pops the top element in one expression
            [[nodiscard]] constexpr T popValue() noexcept(std::is_nothrow_move_constructible_v<T>) {
                assert(!this->entries.empty());
                T value = std::move(this->entries.back());
                this->entries.pop_back();
                return value;
            }

            // Reference to the top element
            [[nodiscard]] constexpr T& top() noexcept {
                assert(!this->entries.empty());
                return this->entries.back();
            }
            [[nodiscard]] constexpr const T& top() const noexcept {
                assert(!this->entries.empty());
                return this->entries.back();
            }

            // Pointer to the top element, or `nullptr` when empty.
            [[nodiscard]] constexpr T* tryTop() noexcept {
                return this->entries.empty() ? nullptr : &(this->entries.back());
            }
            [[nodiscard]] constexpr const T* tryTop() const noexcept {
                return this->entries.empty() ? nullptr : &(this->entries.back());
            }

            // Indexed lookback from the top (`0` == `top()`, `1` == parent below `top()`).
            [[nodiscard]] constexpr T& peek(size_t depthFromTop) noexcept {
                assert(depthFromTop < this->entries.size());
                return this->entries[this->entries.size() - 1u - depthFromTop];
            }
            [[nodiscard]] constexpr const T& peek(size_t depthFromTop) const noexcept {
                assert(depthFromTop < this->entries.size());
                return this->entries[this->entries.size() - 1u - depthFromTop];
            }

            // Contiguous view of elements pushed since `offset` (empty if `offset >= size()`).
            [[nodiscard]] constexpr std::span<T> sliceFrom(size_t offset) noexcept {
                assert(offset <= this->entries.size());
                return (offset < this->entries.size())
                    ? std::span<T>(this->entries.data() + offset, this->entries.size() - offset)
                    : std::span<T>{};
            }
            [[nodiscard]] constexpr std::span<const T> sliceFrom(size_t offset) const noexcept {
                assert(offset <= this->entries.size());
                return (offset < this->entries.size())
                    ? std::span<const T>(this->entries.data() + offset, this->entries.size() - offset)
                    : std::span<const T>{};
            }

            // Rewinds the stack to `newSize` while preserving capacity
            constexpr void truncate(size_t newSize) noexcept {
                assert(newSize <= this->entries.size());
                if (newSize < this->entries.size()) {
                    this->entries.erase(
                        this->entries.begin() + static_cast<std::ptrdiff_t>(newSize),
                        this->entries.end()
                    );
                }
            }

            // Capacity & Views
            [[nodiscard]] constexpr bool empty() const noexcept {
                return this->entries.empty();
            }
            [[nodiscard]] constexpr size_t size() const noexcept {
                return this->entries.size();
            }
            [[nodiscard]] constexpr size_t capacity() const noexcept {
                return this->entries.capacity();
            }

            constexpr void reserve(size_t minCapacity) {
                this->entries.reserve(minCapacity);
            }
            constexpr void clear() noexcept {
                this->entries.clear();
            }
            constexpr void reset(bool trimExcess, size_t maxRetainedCap) noexcept {
                Utility::resetBuffer(this->entries, trimExcess, maxRetainedCap);
            }

            // Bottom-to-top (insertion-order) contiguous view
            [[nodiscard]] constexpr std::span<T> asSpan() noexcept {
                return this->entries;
            }
            [[nodiscard]] constexpr std::span<const T> asSpan() const noexcept {
                return this->entries;
            }

            // Top-to-bottom (innermost-to-outermost) range view
            [[nodiscard]] constexpr auto topToBottom() noexcept {
                return std::views::reverse(this->entries);
            }
            [[nodiscard]] constexpr auto topToBottom() const noexcept {
                return std::views::reverse(this->entries);
            }

            // Extended functionality

            // Bulk-pushes `items` in order (single capacity check + bulk copy)
            constexpr void pushRange(std::span<const T> items) {
                this->entries.insert(this->entries.end(), items.begin(), items.end());
            }
            // Bulk-pushes `items` in reverse order (so `popValue()` visits `items[0]` first in pre-order DFS)
            constexpr void pushRangeReverse(std::span<const T> items) {
                this->entries.insert(this->entries.end(), items.rbegin(), items.rend());
            }

            // Moves and pops the top element into `out`, returning false when empty
            [[nodiscard]] constexpr bool tryPop(T &out) noexcept(std::is_nothrow_move_assignable_v<T>) {
                if (this->entries.empty()) {
                    return false;
                }
                out = std::move(this->entries.back());
                this->entries.pop_back();
                return true;
            }
            // Discards the top element and returns true only if `pred(top())` holds
            template <typename Pred>
            constexpr bool popIf(Pred &&pred) noexcept(std::is_nothrow_invocable_v<Pred, const T&>) {
                if (this->entries.empty() || !pred(std::as_const(this->entries.back()))) {
                    return false;
                }
                this->entries.pop_back();
                return true;
            }
            // Moves and pops the top element into `out` only if `pred(top())` holds
            template <typename Pred>
            [[nodiscard]] constexpr bool popIf(T &out, Pred &&pred) noexcept(
                std::is_nothrow_invocable_v<Pred, const T&> && std::is_nothrow_move_assignable_v<T>
            ) {
                if (this->entries.empty() || !pred(std::as_const(this->entries.back()))) {
                    return false;
                }
                out = std::move(this->entries.back());
                this->entries.pop_back();
                return true;
            }

            // Returns a pointer to the innermost (top-most) element satisfying `pred`, or `nullptr`
            template <typename Pred>
            [[nodiscard]] constexpr T* findTop(Pred &&pred) {
                for (auto it = this->entries.rbegin(); it != this->entries.rend(); ++it) {
                    if (pred(*it)) {
                        return &(*it);
                    }
                }
                return nullptr;
            }
            template <typename Pred>
            [[nodiscard]] constexpr const T* findTop(Pred &&pred) const {
                for (auto it = this->entries.rbegin(); it != this->entries.rend(); ++it) {
                    if (pred(*it)) {
                        return &(*it);
                    }
                }
                return nullptr;
            }
    };
}
