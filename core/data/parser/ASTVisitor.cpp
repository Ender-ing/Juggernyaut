/**
 * @brief 
 * Abstract Syntax Tree Visitor
**/

#include "ASTVisitor.hpp"

namespace Data::Parser {
    void ASTVisitor::resetStack(bool trimExcess) noexcept {
        this->stack.clear();
        if (trimExcess && this->stack.capacity() > MAX_RETAINED_STACK_CAPACITY) {
            std::vector<Frame>{}.swap(this->stack);
        }
    }

    ASTVisitor::ASTVisitor(ASTVisitorConfigs visitorConfigs) noexcept
        : configs(visitorConfigs) {}
    void ASTVisitor::setConfigs(ASTVisitorConfigs visitorConfigs) noexcept {
        this->configs = visitorConfigs;
    }
    const ASTVisitorConfigs& ASTVisitor::getConfigs() const noexcept {
        return this->configs;
    }

    // Live Ancestor Queries
    uint32_t ASTVisitor::depth() const noexcept {
        return static_cast<uint32_t>(this->stack.size());
    }
    ASTNodeId ASTVisitor::parentId() const noexcept {
        return this->stack.empty() ? INVALID_AST_NODE_ID : this->stack.back().parentId;
    }
    const ASTNode* ASTVisitor::parentNode(const AST &ast) const noexcept {
        const ASTNodeId pid = this->parentId();
        return pid < ast.nodes.size() ? &ast.nodes[pid] : nullptr;
    }
}
