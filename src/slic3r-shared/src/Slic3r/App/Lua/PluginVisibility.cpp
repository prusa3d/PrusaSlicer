#include "Slic3r/App/Lua/PluginVisibility.hpp"

#include "Slic3r/Biz/Expr/Eval.hpp"

#include <algorithm>
#include <type_traits>

#include <fmt/format.h>

namespace Slic3r::App::Lua {

namespace {

namespace Expr = Domain::Expr;
using Biz::Expr::EvalError;

enum class ValueKind
{
    Bool,
    Number,
    String,
    RegEx
};

ValueKind value_kind(const PluginParamDef& param)
{
    if (param.type == "bool") {
        return ValueKind::Bool;
    }
    if (param.type == "int" || param.type == "float") {
        return ValueKind::Number;
    }
    return ValueKind::String;
}

/// Finds the kind of an expression. Unlike an evaluation it visits both sides of `and` and `or`.
struct KindResolver : boost::static_visitor<ValueKind>
{
    explicit KindResolver(const PluginParamDefs& params) : params(params) {}

    ValueKind operator()(bool) const { return ValueKind::Bool; }
    ValueKind operator()(double) const { return ValueKind::Number; }
    ValueKind operator()(const std::string&) const { return ValueKind::String; }
    ValueKind operator()(const Expr::RegEx&) const { return ValueKind::RegEx; }

    ValueKind operator()(const Expr::Binary& binary) const
    {
        const ValueKind left  = resolve(binary.left);
        const ValueKind right = resolve(binary.right);
        switch (binary.op) {
        case Expr::BinaryOp::Add:
        case Expr::BinaryOp::Subtract:
        case Expr::BinaryOp::Multiply:
        case Expr::BinaryOp::Divide:
            require(left == ValueKind::Number && right == ValueKind::Number, "arithmetic needs numbers");
            return ValueKind::Number;
        case Expr::BinaryOp::And:
        case Expr::BinaryOp::Or:
            require(
                left == ValueKind::Bool && right == ValueKind::Bool,
                "'and' and 'or' need true or false on both sides"
            );
            return ValueKind::Bool;
        case Expr::BinaryOp::RegExMatch:
            // Matching can throw for some texts, i.e. while the user edits.
            throw EvalError("patterns are not supported");
        case Expr::BinaryOp::Eq:
        case Expr::BinaryOp::NotEq:
        case Expr::BinaryOp::Lt:
        case Expr::BinaryOp::LtEq:
        case Expr::BinaryOp::Gt:
        case Expr::BinaryOp::GtEq:
            require(left == right, "both sides of a comparison need the same type");
            return ValueKind::Bool;
        }
        UNREACHABLE("Unknown binary op");
    }

    ValueKind operator()(const Expr::Unary& unary) const
    {
        const ValueKind kind = resolve(unary.expr);
        if (unary.op == Expr::UnaryOp::Not) {
            require(kind == ValueKind::Bool, "'not' needs true or false");
        } else {
            require(kind == ValueKind::Number, "a sign needs a number");
        }
        return kind;
    }

    ValueKind operator()(const Expr::FuncCall& call) const
    {
        throw EvalError(fmt::format("unknown function '{}'", call.name));
    }

    ValueKind operator()(const Expr::VarRef& var) const
    {
        const auto it = std::ranges::find(params, var.name, &PluginParamDef::name);
        require(it != params.end(), fmt::format("unknown param '{}'", var.name));
        return value_kind(*it);
    }

    ValueKind resolve(const Expr::ExprAst& expr) const { return boost::apply_visitor(*this, expr); }

private:
    static void require(bool condition, const std::string& message)
    {
        if (!condition) {
            throw EvalError(message);
        }
    }

    const PluginParamDefs& params;
};

tl::expected<void, std::string>
check_condition(const std::optional<Expr::ExprAst>& condition, const PluginParamDefs& params)
{
    if (!condition.has_value()) {
        return {};
    }
    try {
        if (KindResolver{params}.resolve(*condition) != ValueKind::Bool) {
            return tl::unexpected{"visible_if must result in true or false"};
        }
    } catch (const EvalError& e) {
        return tl::unexpected{fmt::format("Invalid visible_if: {}", e.what())};
    }
    return {};
}

Biz::Expr::Value to_expr_value(const PluginParamValue& value)
{
    return std::visit(
        []<typename T>(const T& v) -> Biz::Expr::Value
        {
            if constexpr (std::is_same_v<T, int>) {
                return static_cast<double>(v);
            } else if constexpr (std::is_same_v<T, Domain::FontDescriptor>) {
                return v.name;
            } else {
                return v;
            }
        },
        value
    );
}

} // namespace

std::vector<PluginParamBlock> param_blocks(const PluginMeta& meta)
{
    std::vector<PluginParamBlock> blocks;
    for (std::size_t i = 0; i < meta.params.size(); ++i) {
        const auto& section = meta.params[i].section;
        if (blocks.empty() || blocks.back().section != section) {
            blocks.push_back({.section = section});
        }
        blocks.back().params.push_back(i);
    }
    return blocks;
}

tl::expected<void, std::string> check_conditions(const PluginMeta& meta)
{
    for (const auto& param : meta.params) {
        if (const auto result = check_condition(param.visible_if, meta.params); !result.has_value()) {
            return tl::unexpected{fmt::format("Param '{}': {}", param.name, result.error())};
        }
    }
    for (const auto& section : meta.sections) {
        if (const auto result = check_condition(section.visible_if, meta.params); !result.has_value()) {
            return tl::unexpected{fmt::format("Section '{}': {}", section.label, result.error())};
        }
    }
    return {};
}

std::vector<PluginBlockVisibility> evaluate_visibility(
    const PluginMeta& meta,
    const std::vector<PluginParamBlock>& blocks,
    const PluginParamValueMap& values
)
{
    Biz::Expr::ValueMap variables;
    for (const auto& [name, value] : values) {
        variables.emplace(name, to_expr_value(value));
    }
    const Biz::Expr::Eval eval;
    const auto holds = [&](const std::optional<Expr::ExprAst>& condition)
    { return !condition.has_value() || boost::get<bool>(eval.eval(*condition, variables)); };

    std::vector<PluginBlockVisibility> result;
    result.reserve(blocks.size());
    const PluginParamBlock* visible_above = nullptr;
    for (const auto& block : blocks) {
        PluginBlockVisibility visibility;
        for (const std::size_t index : block.params) {
            visibility.params.push_back(holds(meta.params[index].visible_if));
        }
        visibility.visible = std::ranges::find(visibility.params, true) != visibility.params.end()
            && (!block.section.has_value() || holds(meta.sections[*block.section].visible_if));
        if (visibility.visible) {
            visibility.separator = visible_above != nullptr
                && (block.section.has_value() || visible_above->section.has_value());
            visible_above = &block;
        }
        result.push_back(std::move(visibility));
    }
    return result;
}

} // namespace Slic3r::App::Lua
