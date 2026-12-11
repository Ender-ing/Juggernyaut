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
