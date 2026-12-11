/**
 * @brief
 * CST-to-AST LoweringTable & AST::toSExpr unit tests
**/

#include "../../gtest.hpp"

// Data
#include "../../../core/data/host/File.hpp"
#include "../../../core/data/parser/AST.hpp"

// Parser
#include "../../../core/parser/Parser.hpp"
#include "../../../core/parser/rules/JugASTMapper.hpp"

namespace Helper {
    std::string formatRegistrationIssues(std::span<const Parser::Lowering::RegistrationIssue> issues) {
        std::string out;
        for (const Parser::Lowering::RegistrationIssue &issue : issues) {
            if (!out.empty()) {
                out.append("\n");
            }
            out.append("kind=");
            out.append(std::to_string(static_cast<uint32_t>(issue.kind)));
            out.append(" target='");
            out.append(issue.targetName);
            out.append("'");
            if (!issue.scopeName.empty()) {
                out.append(" scope='");
                out.append(issue.scopeName);
                out.append("'");
            }
            if (issue.parentKind != Data::Parser::ASTKind::None) {
                out.append(" parent=");
                out.append(Data::Parser::astKindName(issue.parentKind));
            }
        }
        return out;
    }
}

TEST(LoweringTableTest, JugLoweringTableHasNoRegistrationIssues) {
    const Parser::Lowering::LoweringTable &table = Parser::Rules::getJugLoweringTable();
    EXPECT_FALSE(table.hasRegistrationIssues())
        << "Jug LoweringTable reported registration issues:\n"
        << Helper::formatRegistrationIssues(table.registrationIssues());
    EXPECT_TRUE(table.registrationIssues().empty());
}

TEST(LoweringTableTest, DetectsInvalidNonexistentSymbolAndFieldRegistrations) {
    using namespace Parser::Lowering;
    LoweringTable table(Parser::Rules::getJugLanguage());

    EXPECT_FALSE(table.hasRegistrationIssues());

    EXPECT_FALSE(table.bindNode("__nonexistent_jug_rule__", Data::Parser::ASTKind::Block));
    EXPECT_FALSE(table.bindDefaultRole("__nonexistent_jug_field__", Data::Parser::ASTRole::Source));

    ASSERT_TRUE(table.hasRegistrationIssues());
    const std::span<const RegistrationIssue> issues = table.registrationIssues();
    ASSERT_EQ(issues.size(), 2u);
    EXPECT_EQ(issues[0].kind, RegistrationIssueKind::MissingSymbol);
    EXPECT_EQ(issues[1].kind, RegistrationIssueKind::MissingField);
}

TEST(LoweringTableTest, DetectsDuplicateSymbolRegistrations) {
    using namespace Parser::Lowering;
    LoweringTable table(Parser::Rules::getJugLanguage());

    EXPECT_FALSE(table.hasRegistrationIssues());

    EXPECT_TRUE(table.bindNode("prog", Data::Parser::ASTKind::Program));
    EXPECT_FALSE(table.bindNode("prog", Data::Parser::ASTKind::Program));

    ASSERT_TRUE(table.hasRegistrationIssues());
    const std::span<const RegistrationIssue> issues = table.registrationIssues();
    ASSERT_EQ(issues.size(), 1u);
    EXPECT_EQ(issues[0].kind, RegistrationIssueKind::DuplicateSymbolRule);
}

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

TEST(ASTSExprTest, ParsedASTContainsNoUnknownNodes) {
    constexpr std::string_view source =
        "import { foo, bar } from \"./local.jug\";\n"
        "import std.io as io;\n"
        "cat;\n"
        "kitty;\n"
        "meow;\n"
        "bad_code;\n";
    Data::Host::File file{};
    file.canonical = "test_lowering.jug";
    file.isValid = true;
    file.content.setFullContent(std::string(source));
    const Parser::Parser parser;
    const Parser::ParseResult result = parser.parse(&file);
    ASSERT_NE(result.ast, nullptr);
    EXPECT_FALSE(result.hasSyntaxErrors);
    const std::string sexpr = result.ast->toSExpr();
    EXPECT_FALSE(sexpr.empty());
    EXPECT_EQ(sexpr.find("?UnknownKind?"), std::string::npos) << "S-expr contained unknown kind:\n" << sexpr;
    EXPECT_EQ(sexpr.find("?unknown_role?"), std::string::npos) << "S-expr contained unknown role:\n" << sexpr;
}
