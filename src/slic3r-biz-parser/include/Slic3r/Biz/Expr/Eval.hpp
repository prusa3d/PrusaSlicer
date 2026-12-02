#pragma once

#include <functional>
#include <map>
#include <span>
#include <vector>
#include <boost/variant/variant.hpp>
#include <boost/variant/get.hpp>

#include "Slic3r/Assert.hpp"
#include "Slic3r/Domain/Expr/ExprAst.hpp"

namespace Slic3r::Biz::Expr {

using Value     = boost::variant<bool, double, std::string, Domain::Expr::RegEx>;
using ValueList = std::vector<Value>;
using Func      = std::function<Value(const ValueList&)>;
using ValueMap  = std::map<std::string, Value>;
using FuncMap   = std::map<std::string, Func>;

/// @brief A list of scopes. A scope holds the variables of one element of the list.
using ScopeList       = std::span<const ValueMap>;
/// @brief Scope lists by name. The lists are views: whoever passes them keeps the scopes alive.
using NamedScopeLists = std::map<std::string, ScopeList, std::less<>>;

namespace Details {

template <typename T>
void verify_type(const Value& v)
{
    ASSERT(v.type() == typeid(T));
}

template <typename Ret, typename... Args, size_t... I>
Value call(const std::function<Ret(Args...)>& func, const ValueList& args, std::index_sequence<I...>)
{
    (verify_type<Args>(args[I]), ...);
    return func(boost::get<Args>(args[I])...);
}

} // namespace Details

template <typename Ret, typename... Args>
Func make_function(const std::function<Ret(Args...)>& func)
{
    return [func](const ValueList& args) {
        ASSERT(args.size() == sizeof...(Args), "Wrong number of arguments");
        return Details::call(func, args, std::make_index_sequence<sizeof...(Args)>());
    };
}

class EvalError : public std::runtime_error
{
public:
    explicit EvalError(const std::string& msg) : std::runtime_error(msg) {}
};

class Eval
{
public:
    using Expr = Domain::Expr::ExprAst;
    using Logger = std::function<void(std::string_view message)>;

    void set_var(const char* name, Value value)
    {
        m_vars[name] = std::move(value);
    }

    void set_var(const char* name, const char* value)
    {
        m_vars[name] = std::string(value);
    }

    void set_vars(const ValueMap& vars)
    {
        for (const auto& [k, v] : vars)
            m_vars[k] = v;
    }

    template <typename Ref, typename... Args>
    void reg_function(const char* name, const std::function<Ref(Args...)>& func)
    {
        m_functions[name] = make_function(func);
    }

    /**
     * @brief Evaluates the expression.
     *
     * A variable is looked up in `extra_vars` first, then in the variables set on this object.
     *
     * Every list in `lists` adds the call `any_<name>(expr)`, where `<name>` is the name of the
     * list. The call is true when `expr` is true for at least one element of the list. The
     * elements are tried in order and the first one that gives true ends the call; an empty list
     * gives false. While `expr` is evaluated for an element, the variables of that element are
     * looked up before all other variables. Calls can be nested; the innermost element wins.
     * The call takes exactly one argument and the argument has to evaluate to a bool.
     *
     * @throws EvalError for an unknown variable or function, for a value of a wrong type, and for
     * `any_<name>` called with another number of arguments than one.
     */
    Value eval(
        const Expr& expr,
        const ValueMap& extra_vars = {},
        const NamedScopeLists& lists = {}
    ) const;

    bool debug_output_enabled() const
    {
        return m_debug_output != nullptr;
    }

    void set_debug_output(Logger logger)
    {
        m_debug_output = std::move(logger);
    }

private:
    FuncMap m_functions;
    ValueMap m_vars;
    Logger m_debug_output{nullptr};
};

std::ostream& operator<<(std::ostream& os, const Value& v);
std::string to_string(const Value& v);

} // namespace Slic3r::Biz::Expr
