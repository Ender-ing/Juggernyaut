/**
 * @brief 
 * Tree-sitter CST walker, syntax error reporter, and CSTConsumer driver
**/

#include "CSTVisitor.hpp"

#include "../internal/cstDiagnostics.hpp"

namespace Parser::Visitors {
    namespace Helper {
        constexpr size_t MAX_RETAINED_STACK_CAPACITY = 4096u;
        constexpr size_t MAX_RETAINED_PENDING_CAPACITY = 16384u;
    }

    void CSTVisitor::resetState(bool trimExcessCapacity) noexcept {
        this->unusedStack.reset(trimExcessCapacity, Helper::MAX_RETAINED_STACK_CAPACITY);
        this->unusedPendingNodes.reset(trimExcessCapacity, Helper::MAX_RETAINED_PENDING_CAPACITY);
        this->traversalStack.reset(trimExcessCapacity, Helper::MAX_RETAINED_STACK_CAPACITY);
        this->extraDepth = 0u;
        this->emittedSyntaxDiagnostics = 0u;
        this->emittedUnusedCSTNodeDiagnostics = 0u;
        this->currentFieldId = ts::FieldId::None;
        this->consumer = ConsumerBridge{};
    }
    void CSTVisitor::visitImpl(const ts::Tree &tree, ConsumerBridge boundConsumer) {
        this->visitImpl(tree.getRootNode(), boundConsumer);
    }
    void CSTVisitor::visitImpl(ts::Node root, ConsumerBridge boundConsumer) {
        struct VisitScopeGuard {
            CSTVisitor *self;
            ~VisitScopeGuard() noexcept {
                self->resetState(true);
            }
        } guard{this};

        this->resetState(false);
        this->consumer = boundConsumer;
        this->syntaxErrors = false;

        if (!root.isNull()) {
            ts::visitWithFields(root, *this);
        }
    }

    // Diagnostics
    void CSTVisitor::emitDiagnostic(Diagnostic &diag) {
        diag.file = this->file;
        if (this->onDiagnostic != nullptr) {
            (*this->onDiagnostic)(diag);
        }
    }
    void CSTVisitor::emitUnusedNodeDiagnostic(ts::Node first, ts::Node last) {
        if (this->onDiagnostic == nullptr || !this->configs.reportUnusedCSTNodes) {
            return;
        }

        if (this->configs.maxUnusedCSTNodeDiagnostics > 0u &&
            this->emittedUnusedCSTNodeDiagnostics >= this->configs.maxUnusedCSTNodeDiagnostics) {
            return;
        }
        ++(this->emittedUnusedCSTNodeDiagnostics);

        Diagnostic diag = Internal::CSTDiagnostics::buildRangedDiagnostic(first, last, this->file);
        USE_CODE(diag, Hint, 200009, "CST-to-AST");
        diag.isUnnecessary = true;
        this->emitDiagnostic(diag);
    }
    void CSTVisitor::reportSyntaxError(ts::Node node, NodeState state) {
        if (state == NodeState::Valid) {
            return;
        }

        this->syntaxErrors = true;
        if (this->consumer.onSyntaxError != nullptr) {
            this->consumer.onSyntaxError(this->consumer.ctx, node);
        }
        if (this->onDiagnostic == nullptr) {
            return;
        }
        if (this->configs.maxSyntaxDiagnostics > 0u &&
            this->emittedSyntaxDiagnostics >= this->configs.maxSyntaxDiagnostics) {
            return;
        }
        ++this->emittedSyntaxDiagnostics;

        const std::string_view source = this->file != nullptr ? this->file->content.view() : std::string_view{};
        Diagnostic diag = buildSyntaxDiagnostic(node, source, this->file);
        this->emitDiagnostic(diag);
    }
    void CSTVisitor::finalizeUnusedFrame(ts::Node node) {
        if (this->unusedStack.empty()) {
            return;
        }
        const UnusedFrame frame = this->unusedStack.popValue();
        const size_t start = frame.pendingStart;
        const auto unusedCapReached = [this]() noexcept {
            return this->configs.maxUnusedCSTNodeDiagnostics > 0u &&
                   this->emittedUnusedCSTNodeDiagnostics >= this->configs.maxUnusedCSTNodeDiagnostics;
        };
        if (unusedCapReached()) {
            this->unusedPendingNodes.truncate(start);
            return;
        }

        UnusedFrame *parentUnused = this->unusedStack.tryTop();
        const uint32_t siblingSeq = (parentUnused != nullptr) ? ++(parentUnused->childCounter) : 0u;

        // Collapse entire unhandled subtree into its parent node
        if (frame.isUnused && !frame.hasUsedDescendant) {
            this->unusedPendingNodes.truncate(start);
            if (parentUnused != nullptr) {
                this->unusedPendingNodes.push(PendingUnused{
                    .node = node,
                    .siblingSeq = siblingSeq,
                });
            } else {
                this->emitUnusedNodeDiagnostic(node, node);
            }
            return;
        }

        // Coalesce contiguous unused sibling runs in O(1) per sibling via `siblingSeq`
        if (parentUnused != nullptr) {
            parentUnused->hasUsedDescendant = true;
        }
        const std::span<const PendingUnused> pending = this->unusedPendingNodes.sliceFrom(start);
        if (!pending.empty()) {
            ts::Node runStart = pending.front().node;
            ts::Node runEnd = runStart;
            uint32_t prevSeq = pending.front().siblingSeq;
            for (size_t i = 1; i < pending.size(); ++i) {
                const PendingUnused &curr = pending[i];
                if (curr.siblingSeq == prevSeq + 1u) {
                    runEnd = curr.node;
                } else {
                    this->emitUnusedNodeDiagnostic(runStart, runEnd);
                    runStart = curr.node;
                    runEnd = curr.node;
                }
                prevSeq = curr.siblingSeq;
            }
            this->emitUnusedNodeDiagnostic(runStart, runEnd);
            this->unusedPendingNodes.truncate(start);
        }
    }
    void CSTVisitor::reportUnusedNode(ts::Node node, NodeState state) {
        if (state != NodeState::Valid || this->extraDepth > 0u) {
            return;
        }
        if (this->onDiagnostic == nullptr || !this->configs.reportUnusedCSTNodes) {
            return;
        }
        if (UnusedFrame *topUnused = this->unusedStack.tryTop()) {
            topUnused->isUnused = true;
            return;
        }
        this->emitUnusedNodeDiagnostic(node, node);
    }

    // Node dispatch hooks
    ts::VisitAction CSTVisitor::onNode(ts::Node node) {
        const TraversalTag *parentTag = this->traversalStack.tryTop();
        const bool parentHandled = (parentTag != nullptr) &&
            (*parentTag == TraversalTag::ConsumerHandled ||
             *parentTag == TraversalTag::ParentInherited);
        const bool consumerHandled = (this->consumer.onValidEnter != nullptr)
            ? this->consumer.onValidEnter(this->consumer.ctx, node, this->currentFieldId)
            : false;

        // Unnamed punctuation/keywords inherit handled status from their enclosing named CST rule
        const bool effectiveHandled = node.isNamed() ? consumerHandled : (consumerHandled || parentHandled);
        const TraversalTag tag = consumerHandled
            ? TraversalTag::ConsumerHandled
            : (effectiveHandled ? TraversalTag::ParentInherited : TraversalTag::ValidUnhandled);

        this->traversalStack.push(tag);
        if (!effectiveHandled) {
            this->reportUnusedNode(node, NodeState::Valid);
        }
        return ts::VisitAction::Continue;
    }
    ts::VisitAction CSTVisitor::onError(ts::Node node) {
        this->reportSyntaxError(node, NodeState::Error);
        return ts::VisitAction::SkipChildren;
    }
    ts::VisitAction CSTVisitor::onUnexpected(ts::Node node) {
        this->reportSyntaxError(node, NodeState::Unexpected);
        return ts::VisitAction::SkipChildren;
    }
    ts::VisitAction CSTVisitor::onMissing(ts::Node node) {
        this->reportSyntaxError(node, NodeState::Missing);
        return ts::VisitAction::SkipChildren;
    }

    void CSTVisitor::configure(CSTVisitorConfigs configurations, const File *targetFile,
        const ModifiableEvent *diagnosticCallback) noexcept {
        this->configs = configurations;
        this->file = targetFile;
        this->onDiagnostic = (diagnosticCallback != nullptr && *diagnosticCallback != nullptr)
            ? diagnosticCallback
            : nullptr;
    }

    void CSTVisitor::visit(const ts::Tree &tree) {
        this->visitImpl(tree.getRootNode(), ConsumerBridge{});
    }
    void CSTVisitor::visit(ts::Node root) {
        this->visitImpl(root, ConsumerBridge{});
    }

    ts::VisitAction CSTVisitor::onEnter(ts::Node node) {
        return this->onEnter(node, ts::FieldId::None);
    }
    ts::VisitAction CSTVisitor::onEnter(ts::Node node, ts::FieldId fieldId) {
        this->currentFieldId = fieldId;
        // Classify syntax errors BEFORE checking `isExtra()` (Tree-sitter marks `ERROR` nodes as extra)
        const NodeState state = classify(node);
        if (state != NodeState::Valid) {
            if (this->extraDepth == 0u) {
                if (UnusedFrame *topUnused = this->unusedStack.tryTop()) {
                    ++(topUnused->childCounter);
                    topUnused->hasUsedDescendant = true;
                }
            }
            this->traversalStack.push(TraversalTag::ExtraOrError);
            switch (state) {
                case NodeState::Error:
                    return this->onError(node);
                case NodeState::Unexpected:
                    return this->onUnexpected(node);
                case NodeState::Missing:
                default:
                    return this->onMissing(node);
            }
        }
        // Skip valid comment / trivia subtrees while splitting unused-node ranges around them
        if (this->extraDepth > 0u) {
            this->traversalStack.push(TraversalTag::ExtraOrError);
            return ts::VisitAction::Continue;
        }
        if (node.isExtra()) {
            // Advance `childCounter` to split sibling runs across comments, and mark
            // `hasUsedDescendant` so enclosing unhandled rules don't collapse over inline comments
            if (UnusedFrame *topUnused = this->unusedStack.tryTop()) {
                ++(topUnused->childCounter);
                topUnused->hasUsedDescendant = true;
            }
            if (!node.hasError()) {
                this->traversalStack.push(TraversalTag::ExtraOrError);
                return ts::VisitAction::SkipChildren;
            }
            this->extraDepth = 1u;
            this->traversalStack.push(TraversalTag::ExtraScope);
            return ts::VisitAction::Continue;
        }
        const bool trackUnused = this->configs.reportUnusedCSTNodes && (this->onDiagnostic != nullptr);
        if (trackUnused) {
            this->unusedStack.push(UnusedFrame{
                .pendingStart = static_cast<uint32_t>(this->unusedPendingNodes.size()),
            });
        }
        const size_t depthBefore = this->traversalStack.size();
        const ts::VisitAction action = this->onNode(node);
        if (this->traversalStack.size() == depthBefore) {
            this->traversalStack.push(TraversalTag::ParentInherited);
        }
        return action;
    }
    void CSTVisitor::onLeave(ts::Node node) {
        if (this->traversalStack.empty()) {
            return;
        }
        const TraversalTag tag = this->traversalStack.popValue();
        if (tag == TraversalTag::ExtraScope) {
            this->extraDepth = 0u;
            return;
        }
        if (tag == TraversalTag::ExtraOrError) {
            return;
        }
        if (tag == TraversalTag::ConsumerHandled && this->consumer.onValidLeave != nullptr) {
            this->consumer.onValidLeave(this->consumer.ctx, node);
        }
        if (!this->unusedStack.empty()) {
            this->finalizeUnusedFrame(node);
        }
    }

    // Static helpers
    NodeState CSTVisitor::classify(ts::Node node) noexcept {
        if (node.isNull()) {
            return NodeState::Error;
        }
        if (node.isError()) {
            const ts::Extent<uint32_t> bytes = node.getByteRange();
            return (node.getNumChildren() == 0u && bytes.end > bytes.start)
                ? NodeState::Unexpected
                : NodeState::Error;
        }
        if (node.isMissing()) {
            return NodeState::Missing;
        }
        return NodeState::Valid;
    }
    Diagnostic CSTVisitor::buildSyntaxDiagnostic(ts::Node node, std::string_view source, const File *originFile) {
        if (node.isNull()) {
            SET_CODE(diag, Error, 200008);
            diag.file = originFile;
            return diag;
        }

        switch (classify(node)) {
            case NodeState::Missing:
                return Internal::CSTDiagnostics::buildMissingDiagnostic(node, source, originFile);
            case NodeState::Unexpected:
                return Internal::CSTDiagnostics::buildUnexpectedDiagnostic(node, source, originFile);
            case NodeState::Error:
            default:
                return Internal::CSTDiagnostics::buildErrorDiagnostic(node, source, originFile);
        }
    }

    bool CSTVisitor::hasSyntaxErrors() const noexcept {
        return this->syntaxErrors;
    }
}
