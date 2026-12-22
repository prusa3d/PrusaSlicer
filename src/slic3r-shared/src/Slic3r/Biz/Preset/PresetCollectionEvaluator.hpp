#pragma once

#include "Slic3r/Log.hpp"

#include "Slic3r/Biz/Preset/PresetEvaluator.hpp"
#include "Slic3r/Biz/Expr/Eval.hpp"

#define DEBUG_CONDITION_EVAL 0

namespace Slic3r::Biz::Preset {

enum class EvalMode
{
    Downstream,
    NodeOnly
};

struct ScopedSourceLocation final
{
    explicit ScopedSourceLocation(const Domain::Preset::SourceLocation& source);
    ~ScopedSourceLocation();

    static std::optional<Domain::Preset::SourceLocation> last_source_location();
};

struct ScopedPresetEvalAssertHandler final
{
    ScopedPresetEvalAssertHandler();
private:
    ScopedAssertHandler m_assert_scope;
};


class PresetCollectionEvaluator {
public:
    PresetCollectionEvaluator(
        const Domain::Preset::Presets& presets,
        const PresetEvaluator::IdentifiedPresets& named_presets,
        Expr::Eval eval,
        const Expr::ValueMap& overrides,
        const std::string& debug_name
    );

    ~PresetCollectionEvaluator();

    /**
     * @brief Evaluates all presets of the collection.
     *
     * @param overrides variables visible in the conditions.
     * @param lists lists the conditions can go over with `any_<list name>(expr)`.
     * @param only_public leaves out the presets whose name is not public.
     */
    PresetEvaluator::EvalPresetContexts eval_preset(
        const Expr::ValueMap& overrides,
        const Expr::NamedScopeLists& lists = {},
        bool only_public = true
    ) const;

private:
    PresetEvaluator::EvalPresetContexts eval_preset(
        const Domain::Preset::PresetNode& node,
        const std::string& root_id,
        Domain::Preset::PresetOrigin origin,
        std::optional<std::string> user_file,
        const PresetEvaluator::EvalPresetContexts& parent_contexts,
        const Expr::ValueMap& overrides,
        const Expr::NamedScopeLists& lists,
        EvalMode mode = EvalMode::Downstream,
        bool skip_condition_eval = false
    ) const;
    bool eval_condition(
        const Expr::ValueMap& overrides,
        const Expr::NamedScopeLists& lists,
        const Domain::Preset::SourceLocatedExpr& expr
    ) const;

    const PresetEvaluator::PresetNodePath& named_preset(const std::string& id) const;

private:
    const Domain::Preset::Presets& m_presets;
    const PresetEvaluator::IdentifiedPresets& m_named_presets;
    Expr::Eval m_eval;

#if DEBUG_CONDITION_EVAL
    std::shared_ptr<spdlog::logger> m_logger;
#endif
};

}

