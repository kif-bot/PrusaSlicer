#pragma once

#include <set>
#include <string>

#include "Slic3r/Biz/Expr/Eval.hpp"
#include "Slic3r/Domain/Expr/ExprAst.hpp"

namespace Slic3r::Biz::Expr {
    Domain::Expr::ExprAst simplify(const Domain::Expr::ExprAst& expr);

    /**
     * @brief Returns the names of the variables @p expr refers to.
     */
    std::set<std::string> referenced_variables(const Domain::Expr::ExprAst& expr);

    /**
     * @brief Replaces the variables of @p expr which @p values contain by their values, and
     * evaluates the parts of the result which no longer refer to a variable. Function calls,
     * and operations which cannot be evaluated (e.g. on mismatched types), are kept.
     */
    Domain::Expr::ExprAst substitute(const Domain::Expr::ExprAst& expr, const ValueMap& values);
}
