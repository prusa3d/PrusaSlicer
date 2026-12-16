#include "Slic3r/Biz/Expr/Eval.hpp"

#include <sstream>
#include <string_view>

#include <boost/variant/static_visitor.hpp>
#include <boost/variant/apply_visitor.hpp>
#include <boost/variant/get.hpp>
#include <fmt/format.h>

#include <Slic3r/Log.hpp>

namespace Slic3r::Biz::Expr {

namespace {

using namespace Domain::Expr;

template <typename T>
T safe_get(const Value& v, const char* op_name)
{
    if (v.type() != typeid(T)) {
        std::ostringstream os;
        os << v;

        throw EvalError(
            fmt::format(
                "Operation {} expecting value of type {} but instead have value {} of type {}",
                op_name,
                v.type().name(),
                os.str(),
                typeid(T).name()
            )
        );
    }
    return boost::get<T>(v);
}

// Name prefix of the calls that go over a list: `any_<list name>(expr)`.
constexpr std::string_view ANY_OF_LIST_PREFIX = "any_";

// Variables of the list elements the expression is being evaluated for, innermost first.
struct ElementScope
{
    const ValueMap& vars;
    const ElementScope* outer{nullptr};
};

struct Evaluator : boost::static_visitor<Value>
{
    Evaluator(
        const ValueMap& base_vars,
        const ValueMap& extra_vars,
        const FuncMap& funcs,
        const NamedScopeLists& lists,
        const ElementScope* scope = nullptr
    )
        : m_base_vars(base_vars)
        , m_extra_vars(extra_vars)
        , m_functions(funcs)
        , m_lists(lists)
        , m_scope(scope)
    {}

    Value operator()(const std::string& v) const
    {
        return v;
    }

    Value operator()(const RegEx& v) const
    {
        return v;
    }

    Value operator()(double v) const
    {
        return v;
    }

    Value operator()(bool v) const
    {
        return v;
    }

    Value operator()(const Binary& v) const
    {
        Value lhs = boost::apply_visitor(*this, v.left);

        // lazy evaluation: making this function instead of directly evaluating it here
        // is an optimization for cases like (true || rhs) and (false && rhs) where the rhs
        // evaluation can be skipped.
        auto eval_rhs = [&]() {
            return boost::apply_visitor(*this, v.right);
        };

        switch (v.op) {
        case BinaryOp::Add:
            return safe_get<double>(lhs, "+") + safe_get<double>(eval_rhs(), "+");
        case BinaryOp::Subtract:
            return safe_get<double>(lhs, "-") - safe_get<double>(eval_rhs(), "-");
        case BinaryOp::Multiply:
            return safe_get<double>(lhs, "*") * safe_get<double>(eval_rhs(), "*");
        case BinaryOp::Divide:
            return safe_get<double>(lhs, "/") / safe_get<double>(eval_rhs(), "/");

        case BinaryOp::Eq:
            return lhs == eval_rhs();
        case BinaryOp::NotEq:
            return lhs != eval_rhs();
        case BinaryOp::Lt:
            return lhs < eval_rhs();
        case BinaryOp::Gt:
            return lhs > eval_rhs();
        case BinaryOp::LtEq:
            return lhs <= eval_rhs();
        case BinaryOp::GtEq:
            return lhs >= eval_rhs();

        case BinaryOp::And:
            return safe_get<bool>(lhs, "&&") && safe_get<bool>(eval_rhs(), "&&");
        case BinaryOp::Or:
            return safe_get<bool>(lhs, "||") || safe_get<bool>(eval_rhs(), "||");
        case BinaryOp::RegExMatch:
            return safe_get<RegEx>(eval_rhs(), "=~").match(safe_get<std::string>(lhs, "=~"));
        }

        UNREACHABLE("Unknown binary op");
    }

    Value operator()(const Unary& v) const
    {
        Value expr = boost::apply_visitor(*this, v.expr);
        // TODO: type mismatched error handling
        switch (v.op) {
        case UnaryOp::Not:
            return !safe_get<bool>(expr, "!");
        case UnaryOp::Plus:
            return expr;
        case UnaryOp::Minus:
            return -safe_get<double>(expr, "unary -");
        }

        UNREACHABLE("Unknown unary op");
    }

    Value operator()(const VarRef& v) const
    {
        for (const ElementScope* scope = m_scope; scope != nullptr; scope = scope->outer) {
            if (auto it = scope->vars.find(v.name); it != scope->vars.end())
                return it->second;
        }
        auto it = m_extra_vars.find(v.name);
        if (it != m_extra_vars.end())
            return it->second;
        it = m_base_vars.find(v.name);
        if (it == m_base_vars.end())
            throw EvalError(fmt::format("Unknown variable '{}'", v.name));
        return it->second;
    }

    Value operator()(const FuncCall& v) const
    {
        // Has to come before the functions: the argument is evaluated once per element,
        // not once before the call.
        if (const ScopeList* list = find_list(v.name))
            return any_of(*list, v);

        auto it = m_functions.find(v.name);
        if (it == m_functions.end())
            throw EvalError(fmt::format("Unknown function '{}'", v.name));
        ValueList args;
        for (const auto& arg : v.args)
            args.emplace_back(boost::apply_visitor(*this, arg));
        return it->second(args);
    }

private:
    // The list a call of this name goes over, nullptr if the name is not `any_<passed list>`.
    const ScopeList* find_list(std::string_view func_name) const
    {
        if (!func_name.starts_with(ANY_OF_LIST_PREFIX))
            return nullptr;
        const auto it = m_lists.find(func_name.substr(ANY_OF_LIST_PREFIX.size()));
        return it == m_lists.end() ? nullptr : &it->second;
    }

    Value any_of(ScopeList list, const FuncCall& call) const
    {
        if (call.args.size() != 1) {
            throw EvalError(
                fmt::format(
                    "Function '{}' expects exactly one argument, got {}",
                    call.name,
                    call.args.size()
                )
            );
        }

        for (const ValueMap& element : list) {
            const ElementScope scope{element, m_scope};
            const Evaluator element_evaluator{m_base_vars, m_extra_vars, m_functions, m_lists, &scope};
            const Value result = boost::apply_visitor(element_evaluator, call.args.front());
            if (safe_get<bool>(result, call.name.c_str()))
                return true;
        }
        return false;
    }

    const ValueMap& m_base_vars;
    const ValueMap& m_extra_vars;
    const FuncMap& m_functions;
    const NamedScopeLists& m_lists;
    const ElementScope* m_scope;
};

} // anonymous namespace

std::ostream& operator<<(std::ostream& os, const Value& v)
{
    ExprPrinter printer(os);
    boost::apply_visitor(printer, v);
    return os;
}

std::string to_string(const Value& v)
{
    std::ostringstream os;
    os << v;
    return os.str();
}

Value Eval::eval(const Expr& expr, const ValueMap& extra_vars, const NamedScopeLists& lists) const
{
    Evaluator evaluator(m_vars, extra_vars, m_functions, lists);
    auto ret = boost::apply_visitor(evaluator, expr);

    if (m_debug_output != nullptr) {
        m_debug_output(fmt::format("Evaluating expression: '{}'  with result {}", to_string(expr), to_string(ret)));
        m_debug_output(fmt::format("Variables:"));
        for (const auto& [k, v] : m_vars)
            m_debug_output(fmt::format("\t{}: {}", k, to_string(v)));
        for (const auto& [k, v] : extra_vars)
            m_debug_output(fmt::format("\t{} (extra): {}", k, to_string(v)));
        for (const auto& [name, list] : lists) {
            for (size_t i = 0; i < list.size(); ++i) {
                for (const auto& [k, v] : list[i])
                    m_debug_output(fmt::format("\t{} ({}[{}]): {}", k, name, i, to_string(v)));
            }
        }
    }

    return ret;
}

} // namespace Slic3r::Biz::Expr
