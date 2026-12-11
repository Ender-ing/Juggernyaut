/**
 * @brief
 * CST-to-AST LoweringTable & AST::toSExpr unit tests
**/

#include "../../gtest.hpp"

// Data
#include "../../../core/data/parser/AST.hpp"

TEST(ASTSExprTest, ReportsUnknownKindAndRoleInSExpr) {
    using namespace Data::Parser;

    AST ast;
    ASTNode root{};

    root.kind = ASTKind::Program;
    root.firstChild = 1u;
    root.childCount = 2u;
    ASTNode unknownKindNode{};
    unknownKindNode.kind = static_cast<ASTKind>(0xFFFFu);
    ASTNode unknownRoleNode{};
    unknownRoleNode.kind = ASTKind::Identifier;
    unknownRoleNode.role = static_cast<ASTRole>(0xFFFFu);

    ast.nodes.push_back(root);
    ast.nodes.push_back(unknownKindNode);
    ast.nodes.push_back(unknownRoleNode);

    const std::string sexpr = ast.toSExpr();
    EXPECT_NE(sexpr.find("?UnknownKind?"), std::string::npos) << "Expected ?UnknownKind? in:\n" << sexpr;
    EXPECT_NE(sexpr.find("?unknown_role?"), std::string::npos) << "Expected ?unknown_role? in:\n" << sexpr;
}

TEST(ASTSExprTest, AllDefinedKindsHaveValidRepresentations) {
    using namespace Data::Parser;

    constexpr uint16_t kindCount = static_cast<uint16_t>(ASTKind::_COUNT);

    // Direct lookup checks for every defined ASTKind and ASTRole
    for (uint16_t k = 0u; k < kindCount; ++k) {
        const auto kind = static_cast<ASTKind>(k);
        const std::string_view name = astKindName(kind);
        EXPECT_FALSE(name.empty()) << "Empty astKindName for ASTKind(" << k << ")";
        EXPECT_NE(name, "?UnknownKind?") << "Missing astKindName for ASTKind(" << k << ")";
    }
}

TEST(ASTSExprTest, AllDefinedRolesHaveValidRepresentations) {
    using namespace Data::Parser;

    constexpr uint16_t roleCount = static_cast<uint16_t>(ASTRole::_COUNT);

    // Direct lookup checks for every defined ASTKind and ASTRole
    for (uint16_t r = 0u; r < roleCount; ++r) {
        const auto role = static_cast<ASTRole>(r);
        const std::string_view name = astRoleName(role);
        EXPECT_NE(name, "?unknown_role?") << "Missing astRoleName for ASTRole(" << r << ")";
        if (role == ASTRole::None) {
            EXPECT_TRUE(name.empty());
        } else {
            EXPECT_FALSE(name.empty()) << "Empty astRoleName for ASTRole(" << r << ")";
        }
    }
}

TEST(ASTSExprTest, CombinedKindsAndRolesContainNoUnknownNodes) {
    using namespace Data::Parser;

    constexpr uint16_t kindCount = static_cast<uint16_t>(ASTKind::_COUNT);
    constexpr uint16_t roleCount = static_cast<uint16_t>(ASTRole::_COUNT);

    // End-to-end AST::toSExpr() check covering every ASTKind and ASTRole
    AST ast;
    const uint32_t totalChildren = static_cast<uint32_t>(kindCount) + static_cast<uint32_t>(roleCount);
    ast.nodes.reserve(1u + totalChildren);

    ASTNode root{};
    root.kind = ASTKind::Program;
    root.firstChild = 1u;
    root.childCount = totalChildren;
    ast.nodes.push_back(root);

    for (uint16_t k = 0u; k < kindCount; ++k) {
        ASTNode node{};
        node.kind = static_cast<ASTKind>(k);
        ast.nodes.push_back(node);
    }
    for (uint16_t r = 0u; r < roleCount; ++r) {
        ASTNode node{};
        node.kind = ASTKind::Identifier;
        node.role = static_cast<ASTRole>(r);
        ast.nodes.push_back(node);
    }

    const std::string sexpr = ast.toSExpr();
    EXPECT_FALSE(sexpr.empty());
    EXPECT_EQ(sexpr.find("?UnknownKind?"), std::string::npos) << "Unknown kind in S-expr:\n" << sexpr;
    EXPECT_EQ(sexpr.find("?unknown_role?"), std::string::npos) << "Unknown role in S-expr:\n" << sexpr;
}
