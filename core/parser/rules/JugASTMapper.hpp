/**
 * @brief
 * Jug language CST-to-AST lowering rules
**/

#pragma once

#include "../lowering/LoweringTable.hpp"

// Rule categories
#include "scopes.hpp"
#include "statements/statements.hpp"

namespace Parser::Rules {
    JUG_PARSER_API void registerBase(Lowering::LoweringTable &table) ;

    // Returns the compiled Tree-sitter language handle for Juggernyaut.
    [[nodiscard]] JUG_PARSER_API ts::Language getJugLanguage() noexcept;

    // Returns the shared read-only Jug CST-to-AST lowering table for `lang`
    [[nodiscard]] JUG_PARSER_API const Lowering::LoweringTable& getJugLoweringTable(ts::Language lang) ;
    // Returns the shared read-only Jug CST-to-AST lowering table using `getJugLanguage()`
    [[nodiscard]] JUG_PARSER_API const Lowering::LoweringTable& getJugLoweringTable() ;
}
