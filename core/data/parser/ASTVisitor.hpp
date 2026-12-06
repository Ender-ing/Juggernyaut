/**
 * @brief 
 * Abstract Syntax Tree Visitor
**/

#pragma once

#include "common/headers.hpp"
#include "../dynamic.hpp" // JUG_DATA_API

#include "AST.hpp"

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4251) // Suppress DLL interface warning for STL types
#endif

namespace Data::Parser {
    using ASTNodeId = uint32_t;

    constexpr ASTNodeId INVALID_AST_NODE_ID = ~ASTNodeId{0};

    enum class ASTVisitAction : uint8_t {
        Continue     = 0, // Visit children (if any), then invoke `onLeave`
        SkipChildren = 1, // Skip subtree (`onLeave` is NOT invoked for this node)
        Stop         = 2  // Abort the entire walk immediately
    };

    struct JUG_DATA_API ASTVisitorConfigs {
        // Automatically skips `ASTKind::Dirty` syntax-error placeholder leaves.
        // Note: Do NOT blindly skip all `ASTFlags::HasError` containers (`Program`/`Block`),
        // so clean sibling declarations/statements inside partially broken scopes still run!
        bool skipDirtyNodes = true;
    };

    template <typename C>
    concept ASTConsumer = requires(C &c, ASTNodeId id, const ASTNode &node) {
        { c.onEnter(id, node) } -> std::same_as<ASTVisitAction>;
    };
    template <typename C>
    concept ASTLeavingConsumer = ASTConsumer<C> && requires(C &c, ASTNodeId id, const ASTNode &node) {
        { c.onLeave(id, node) } -> std::same_as<void>;
    };

    class JUG_DATA_API ASTVisitor {
        private:
            // 12B trivially copyable frame (5 frames per 64B cache line)
            struct Frame {
                ASTNodeId parentId = 0;
                uint32_t nextIdx = 0;
                uint32_t endIdx = 0;
            };
            static constexpr size_t MAX_RETAINED_STACK_CAPACITY = 512u;
            std::vector<Frame> stack;

            ASTVisitorConfigs configs{};

            void resetStack(bool trimExcess) noexcept;
        public:
            explicit ASTVisitor(ASTVisitorConfigs visitorConfigs = {}) noexcept;
            void setConfigs(ASTVisitorConfigs visitorConfigs) noexcept;
            [[nodiscard]] const ASTVisitorConfigs& getConfigs() const noexcept;

            // Live Ancestor Queries
            // (valid inside `onEnter` AND `onLeave`)
            [[nodiscard]] uint32_t depth() const noexcept;;
            [[nodiscard]] ASTNodeId parentId() const noexcept;
            [[nodiscard]] const ASTNode* parentNode(const AST &ast) const noexcept;

            // Walks up active ancestors from innermost parent -> root
            // (`O(depth)`. Ideal for checking enclosing `FuncDecl`, loop (`end`/`skip`),
            // or `SwitchStmt` (`fall`).
            template <typename Pred>
            [[nodiscard]] ASTNodeId findAncestor(const AST &ast, Pred &&pred) const {
                const ASTNode * const nodes = ast.nodes.data();
                const size_t total = ast.nodes.size();
                for (auto it = this->stack.rbegin(); it != this->stack.rend(); ++it) {
                    if (it->parentId < total && pred(it->parentId, nodes[it->parentId])) {
                        return it->parentId;
                    }
                }
                return INVALID_AST_NODE_ID;
            }

            // Primary Consumer Walk
            // @Invariant: `onLeave(id, node)` is called iff `onEnter(id, node)` returned `Continue`
            // (unless aborted mid-walk via `Stop`), keeping consumer scope stacks strictly balanced.
            template <ASTConsumer C>
            void visit(const AST &ast, C &consumer, ASTNodeId rootId = 0u) {
                struct Cleanup {
                    ASTVisitor *self;
                    ~Cleanup() noexcept { self->resetStack(true); }
                } cleanup{this};

                this->resetStack(false);
                const ASTNode * const nodes = ast.nodes.data();
                const size_t totalNodes = ast.nodes.size();
                if (rootId >= totalNodes) {
                    return;
                }
                const ASTNode &root = nodes[rootId];

                if (this->configs.skipDirtyNodes && root.kind == ASTKind::Dirty) {
                    return;
                }

                const ASTVisitAction rootAction = consumer.onEnter(rootId, root);
                if (rootAction != ASTVisitAction::Continue) {
                    return;
                }

                if (root.childCount == 0u || (static_cast<size_t>(root.firstChild) + root.childCount) > totalNodes) {
                    if constexpr (ASTLeavingConsumer<C>) {
                        consumer.onLeave(rootId, root);
                    }
                    return;
                }

                if (this->stack.capacity() < 64u) {
                    this->stack.reserve(64u);
                }
                this->stack.push_back(Frame{
                    .parentId = rootId,
                    .nextIdx  = root.firstChild,
                    .endIdx   = root.firstChild + root.childCount,
                });

                size_t visited = 1u;
                while (!this->stack.empty()) {
                    Frame &top = this->stack.back();

                    // Pop the current stack
                    if (top.nextIdx >= top.endIdx) {
                        const ASTNodeId finishedId = top.parentId;
                        this->stack.pop_back();
                        if constexpr (ASTLeavingConsumer<C>) {
                            consumer.onLeave(finishedId, nodes[finishedId]);
                        }
                        continue;
                    }

                    const ASTNodeId childId = top.nextIdx++;
                    if (++visited > totalNodes) [[unlikely]] {
                        break; // Corrupted child-slice cycle guard
                    }
                    const ASTNode &child = nodes[childId];

                    if (this->configs.skipDirtyNodes && child.kind == ASTKind::Dirty) [[unlikely]] {
                        continue;
                    }

                    const ASTVisitAction action = consumer.onEnter(childId, child);
                    if (action == ASTVisitAction::Continue) {
                        const uint32_t count = child.childCount;
                        const uint32_t first = child.firstChild;
                        if (count > 0u && (static_cast<size_t>(first) + count) <= totalNodes) {
                            this->stack.push_back(Frame{
                                .parentId = childId,
                                .nextIdx  = first,
                                .endIdx   = first + count,
                            });
                        } else if constexpr (ASTLeavingConsumer<C>) {
                            // Leaf fast-path: skips stack push/pop completely
                            consumer.onLeave(childId, child);
                        }
                    } else if (action == ASTVisitAction::Stop) [[unlikely]] {
                        break;
                    }
                }
            }

            // Lambda Convenience Overload
            // (for quick queries & tests)
            template <typename EnterFn>
                requires std::invocable<EnterFn, ASTNodeId, const ASTNode&>
            void visit(const AST &ast, EnterFn &&onEnterFn, ASTNodeId rootId = 0u) {
                struct LambdaAdapter {
                    EnterFn &fn;
                    ASTVisitAction onEnter(ASTNodeId id, const ASTNode &node) { return fn(id, node); }
                } adapter{onEnterFn};

                this->visit(ast, adapter, rootId);
            }
    };
}

#ifdef _MSC_VER
#pragma warning(pop)
#endif
