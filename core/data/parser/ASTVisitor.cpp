/**
 * @brief 
 * Abstract Syntax Tree Visitor
**/

#include "ASTVisitor.hpp"

namespace Data::Parser {
    void ASTVisitor::resetStack(bool trimExcess) noexcept {
        this->stack.reset(trimExcess, MAX_RETAINED_STACK_CAPACITY);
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
        const Frame *top = this->stack.tryTop();
        return (top != nullptr) ? top->parentId : INVALID_AST_NODE_ID;
    }
    const ASTNode* ASTVisitor::parentNode(const AST &ast) const noexcept {
        const ASTNodeId pid = this->parentId();
        return pid < ast.nodes.size() ? &ast.nodes[pid] : nullptr;
    }
}
