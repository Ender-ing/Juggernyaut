/**
 * @brief
 * Jug language CST-to-AST lowering rules
**/

#include "JugASTMapper.hpp"

// C++ headers
#include <cassert>

// Base rules
#include "base/identifiers.hpp"
#include "base/literals.hpp"

// Grab tree sitter language
extern "C" const TSLanguage* tree_sitter_jug(void); 

namespace Parser::Rules {
    void registerBase(Lowering::LoweringTable &table) {
        Base::registerIdentifiers(table);
        Base::registerLiterals(table);
    }

    ts::Language getJugLanguage() noexcept {
        return ts::Language{tree_sitter_jug()};
    }

    const Lowering::LoweringTable& getJugLoweringTable(ts::Language lang) {
        // Read-only shared instance
        static const Lowering::LoweringTable instance = [&]() {
            Lowering::LoweringTable t(lang);
            registerBase(t);
            registerScopes(t);
            registerStatements(t);

            assert(!t.hasRegistrationIssues());
            return t;
        }();
        return instance;
    }
    const Lowering::LoweringTable& getJugLoweringTable() {
        return getJugLoweringTable(getJugLanguage());
    }
}
