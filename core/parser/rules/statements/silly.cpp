/**
 * @brief
 * Jug `import` statement lowering rules & dependency extraction
**/

#include "silly.hpp"

// Lowering & literals
#include "../../lowering/ASTBuilder.hpp"
#include "../base/literals.hpp"

namespace Parser::Rules::Statements {
    void registerSilly(Lowering::LoweringTable &table) {
        using namespace Data::Parser;
        table.bindNode("stat_silly", ASTKind::SillyStmt);
        table.bindCSTParentModifier("stat_silly", "cat",      SillySubKind::Cat);
        table.bindCSTParentModifier("stat_silly", "kitty",    SillySubKind::Kitty);
        table.bindCSTParentModifier("stat_silly", "meow",     SillySubKind::Meow);
        table.bindCSTParentModifier("stat_silly", "bad_code", SillySubKind::BadCode);
    }
}
