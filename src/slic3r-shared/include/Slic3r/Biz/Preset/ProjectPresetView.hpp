#pragma once
#include <algorithm>
#include <array>
#include <functional>
#include <ranges>
#include <span>
#include <utility>

#include "Slic3r/Domain/Preset/Bundle.hpp"
#include "Slic3r/Domain/Preset/SelectedPreset.hpp"
#include "Slic3r/Biz/Preset/PresetInteractorProjectContext.hpp"

namespace Slic3r::Biz::Preset {

template <typename T>
using PresetViewElement = std::pair<std::reference_wrapper<const T>, bool>;

namespace Details {
/**
 * @brief Lazy view over bundle items (paired with false) followed by runtime items (paired with true).
 * Replaces range-v3 views::concat, the library was dropped to save compilation time.
 */
template <typename T, std::ranges::view Bundle, std::ranges::view Runtime>
class ConcatView : public std::ranges::view_interface<ConcatView<T, Bundle, Runtime>>
{
public:
    class Iterator
    {
    public:
        using value_type      = PresetViewElement<T>;
        using difference_type = std::ptrdiff_t;

        Iterator() = default;

        Iterator(
            std::ranges::iterator_t<const Bundle> bundle,
            std::ranges::iterator_t<const Bundle> bundle_end,
            std::ranges::iterator_t<const Runtime> runtime
        ) :
            m_bundle(bundle),
            m_bundle_end(bundle_end),
            m_runtime(runtime)
        {}

        value_type operator*() const
        {
            return m_bundle != m_bundle_end ?
                value_type{*m_bundle, false} :
                value_type{*m_runtime, true};
        }

        Iterator& operator++()
        {
            if (m_bundle != m_bundle_end) {
                ++m_bundle;
            } else {
                ++m_runtime;
            }
            return *this;
        }

        Iterator operator++(int)
        {
            Iterator copy = *this;
            ++*this;
            return copy;
        }

        bool operator==(const Iterator&) const = default;

    private:
        std::ranges::iterator_t<const Bundle> m_bundle;
        std::ranges::iterator_t<const Bundle> m_bundle_end;
        std::ranges::iterator_t<const Runtime> m_runtime;
    };

    ConcatView(Bundle bundle, Runtime runtime) :
        m_bundle(std::move(bundle)),
        m_runtime(std::move(runtime))
    {}

    Iterator begin() const
    {
        return {
            std::ranges::begin(m_bundle),
            std::ranges::end(m_bundle),
            std::ranges::begin(m_runtime)
        };
    }

    Iterator end() const
    {
        return {
            std::ranges::end(m_bundle),
            std::ranges::end(m_bundle),
            std::ranges::end(m_runtime)
        };
    }

    size_t size() const
    {
        return std::ranges::size(m_bundle) + std::ranges::size(m_runtime);
    }

    PresetViewElement<T> operator[](size_t index) const
    {
        const size_t bundle_size = std::ranges::size(m_bundle);
        return index < bundle_size ?
            PresetViewElement<T>{m_bundle[index], false} :
            PresetViewElement<T>{m_runtime[index - bundle_size], true};
    }

private:
    Bundle m_bundle;
    Runtime m_runtime;
};

template <typename T, std::ranges::view Bundle, std::ranges::view Runtime>
ConcatView<T, Bundle, Runtime> concat_items(Bundle bundle, Runtime runtime)
{
    return {std::move(bundle), std::move(runtime)};
}

template <typename Value>
const Value* find_with_same_value(const auto& items, const Value& v)
{
    const auto it = std::ranges::
        find_if(items, [&v](const auto& pair) { return pair.first.get().has_same_values(v); });

    return it == items.end() ? nullptr : &(*it).first.get();
}

bool has_conflicting_id(const auto& items, const std::string& id)
{
    const auto it =
        std::ranges::find_if(items, [&id](const auto& pair) { return pair.first.get().id == id; });

    return it != items.end();
}

} // namespace Details

/**
 * @brief Unified view at hw printer configs either loaded from preset_bundle
 * or loaded into runtime as part of the project. Use `items()` function to get for-range friendly
 * iterator over items of `const HwPrinterConfig&` type.
 */
class HwPrinterConfigProjectView
{
public:
    using Value = Domain::Preset::HwPrinterConfig;

    HwPrinterConfigProjectView(const Domain::Preset::Bundle& m_bundle, const RuntimePresets& m_presets) :
        m_bundle(m_bundle),
        m_runtime(m_presets)
    {}

    /**
     * @brief Get iterator-like view over printer config.
     * @return For-range iterable of `std::pair<std::ref_wrapper<HwPrinterConfig>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * HwPrinterConfigProjectView view =  ...;
     * for (const auto [hw_config_ref, is_runtime] : view.items()) {
     *     const auto& hw_config = hw_config_ref.get();
     *     // do stuff with hw_config and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto items() const
    {
        return Details::concat_items<Value>(
            std::views::values(m_bundle.printer_configs),
            std::views::values(m_runtime.printer_configs)
        );
    }

    [[nodiscard]] const Value* find_with_same_values(const Value& v) const
    {
        return Details::find_with_same_value(items(), v);
    }

    [[nodiscard]] bool has_conflicting_id(const std::string& id) const
    {
        return Details::has_conflicting_id(items(), id);
    }

private:
    const Domain::Preset::Bundle& m_bundle;
    const RuntimePresets& m_runtime;
};

/**
 * @brief Unified view at printer presets either loaded from preset_bundle
 * or loaded into runtime as part of the project. Use `items()` function to get for-range friendly
 * iterator over items of `const EvaluatedPrinterPreset::Preset&` type.
 */
class PrinterPresetProjectView
{
public:
    using ValueParent = Domain::Preset::EvaluatedPrinterPreset;
    using Value = Domain::Preset::EvaluatedPrinterPreset::Preset;

    PrinterPresetProjectView(const Domain::Preset::EvaluatedPrinterPresets& evaluated_presets, const RuntimePresets& presets, std::string hw_config_id) :
        m_evaluated_presets(evaluated_presets),
        m_runtime(presets),
        m_hw_config_id(std::move(hw_config_id))
    {}

    PrinterPresetProjectView(const Domain::Preset::Bundle& bundle, const RuntimePresets& presets, std::string hw_config_id) :
        PrinterPresetProjectView(bundle.evaluated_presets, presets, std::move(hw_config_id))
    {}

    /**
     * @brief Get iterator-like view over printer presets.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedPrinterPreset::Preset>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * PrinterPresetProjectView view =  ...;
     * for (const auto [printer_preset_ref, is_runtime] : view.items()) {
     *     const auto& printer_preset = printer_preset.get();
     *     // do stuff with printer_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto items() const
    {
        auto bundle_it = m_evaluated_presets.find(m_hw_config_id);
        auto runtime_it = m_runtime.printer.find(m_hw_config_id);

        auto bundle_span = bundle_it == m_evaluated_presets.end() ? std::span<const ValueParent>{} : bundle_it->second;
        auto runtime_span = runtime_it == m_runtime.printer.end() ? std::span<const Value>{} : runtime_it->second;

        auto bundle_view =
            bundle_span | std::views::transform(&Domain::Preset::EvaluatedPrinterPreset::preset);

        return Details::concat_items<Value>(bundle_view, runtime_span);
    }

    [[nodiscard]] const Value* find_with_same_values(const Value& v) const
    {
        return Details::find_with_same_value(items(), v);
    }

    [[nodiscard]] bool has_conflicting_id(const std::string& id) const
    {
        return Details::has_conflicting_id(items(), id);
    }

private:
    const Domain::Preset::EvaluatedPrinterPresets& m_evaluated_presets;
    const RuntimePresets& m_runtime;
    const std::string m_hw_config_id;
};


/**
 * @brief Unified view at print presets either loaded from preset_bundle
 * or loaded into runtime as part of the project. Use `items()` function to get for-range friendly
 * iterator over items of `const EvaluatedPrintPreset::Preset&` type.
 */
class PrintPresetProjectView
{
public:
    using ValueParent = Domain::Preset::EvaluatedPrintPreset;
    using Value = Domain::Preset::EvaluatedPrintPreset::Preset;

    PrintPresetProjectView(const Domain::Preset::EvaluatedPrinterPresets& evaluated_presets, const RuntimePresets& presets, std::string hw_config_id, std::string printer_id) :
        m_evaluated_presets(evaluated_presets),
        m_runtime(presets),
        m_hw_config_id(std::move(hw_config_id)),
        m_printer_id(std::move(printer_id))
    {}

    PrintPresetProjectView(const Domain::Preset::Bundle& bundle, const RuntimePresets& presets, std::string hw_config_id, std::string printer_id) :
        PrintPresetProjectView(bundle.evaluated_presets, presets, std::move(hw_config_id), std::move(printer_id))
    {}

    /**
     * @brief Get iterator-like view over print presets.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedPrintPreset::Preset>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * PrintPresetProjectView view =  ...;
     * for (const auto [print_preset_ref, is_runtime] : view.items()) {
     *     const auto& print_preset = print_preset.get();
     *     // do stuff with print_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto items() const
    {
        auto bundle_printer = Domain::Preset::find_printer_preset(m_evaluated_presets, m_hw_config_id, m_printer_id);
        auto runtime_it = m_runtime.print.find({m_hw_config_id, m_printer_id});

        auto bundle_span = bundle_printer == nullptr ? std::span<const ValueParent>{} : bundle_printer->prints;
        auto runtime_span = runtime_it == m_runtime.print.end() ? std::span<const Value>{} : runtime_it->second;

        auto bundle_view =
            bundle_span | std::views::transform(&Domain::Preset::EvaluatedPrintPreset::preset);

        return Details::concat_items<Value>(bundle_view, runtime_span);
    }

    [[nodiscard]] const Value* find_with_same_values(const Value& v) const
    {
        return Details::find_with_same_value(items(), v);
    }

    [[nodiscard]] bool has_conflicting_id(const std::string& id) const
    {
        return Details::has_conflicting_id(items(), id);
    }

private:
    const Domain::Preset::EvaluatedPrinterPresets& m_evaluated_presets;
    const RuntimePresets& m_runtime;
    const std::string m_hw_config_id;
    const std::string m_printer_id;
};

/**
 * @brief Unified view at tool-print presets either loaded from preset_bundle
 * or loaded into runtime as part of the project. Use `items()` function to get for-range friendly
 * iterator over items of `const EvaluatedToolPrintPreset::Preset&` type.
 */
class ToolPrintPresetProjectView
{
public:
    using ValueParent = Domain::Preset::EvaluatedToolPrintPreset;
    using Value = Domain::Preset::EvaluatedToolPrintPreset::Preset;
    using IteratedValue = std::pair<std::reference_wrapper<const Value>, bool>;

    ToolPrintPresetProjectView(const Domain::Preset::EvaluatedPrinterPresets& evaluated_presets, const RuntimePresets& presets, std::string hw_config_id, std::string printer_id, std::string print_id, size_t tool_index) :
        m_evaluated_presets(evaluated_presets),
        m_runtime(presets),
        m_hw_config_id(std::move(hw_config_id)),
        m_printer_id(std::move(printer_id)),
        m_print_id(std::move(print_id)),
        m_tool_index(tool_index)
    {}

    ToolPrintPresetProjectView(const Domain::Preset::Bundle& bundle, const RuntimePresets& presets, std::string hw_config_id, std::string printer_id, std::string print_id, size_t tool_index) :
        ToolPrintPresetProjectView(bundle.evaluated_presets, presets, std::move(hw_config_id), std::move(printer_id), std::move(print_id), tool_index)
    {}

    /**
     * @brief Get iterator-like view over tool-print presets.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedToolPrintPreset::Preset>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * ToolPrintPresetProjectView view =  ...;
     * for (const auto [tool_print_preset_ref, is_runtime] : view.items()) {
     *     const auto& tool_print_preset = tool_print_preset.get();
     *     // do stuff with tool_print_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto items() const
    {
        auto bundle_printer = Domain::Preset::find_printer_preset(m_evaluated_presets, m_hw_config_id, m_printer_id);
        auto bundle_print = bundle_printer ? bundle_printer->find_print_preset_by_id(m_print_id) : nullptr;
        auto runtime_it = m_runtime.tool_print.find({m_hw_config_id, m_printer_id, m_print_id});

        auto bundle_span = bundle_print == nullptr ? std::span<const ValueParent>{} : bundle_print->tools.at(m_tool_index);
        auto runtime_span = runtime_it == m_runtime.tool_print.end() ? std::span<const Value>{} : runtime_it->second.at(m_tool_index);

        auto bundle_view =
            bundle_span | std::views::transform(&Domain::Preset::EvaluatedToolPrintPreset::preset);

        return Details::concat_items<Value>(bundle_view, runtime_span);
    }

    [[nodiscard]] const Value* find_with_same_values(const Value& v) const
    {
        return Details::find_with_same_value(items(), v);
    }

    [[nodiscard]] bool has_conflicting_id(const std::string& id) const
    {
        return Details::has_conflicting_id(items(), id);
    }

private:
    const Domain::Preset::EvaluatedPrinterPresets& m_evaluated_presets;
    const RuntimePresets& m_runtime;
    const std::string m_hw_config_id;
    const std::string m_printer_id;
    const std::string m_print_id;
    size_t m_tool_index;
};

/**
 * @brief Tells which print presets of a printer preset the enabled material slots (extruders)
 * can use. A print preset covers a slot when it has a tool-print preset for the tool of the slot.
 * Slots are given as SelectedPreset::enabled_extruders: empty means only the first one.
 */
class PrintCoverageProjectView
{
public:
    PrintCoverageProjectView(
        const Domain::Preset::EvaluatedPrinterPresets& evaluated_presets,
        const RuntimePresets& presets,
        const Domain::Preset::HwPrinterConfig& hw_config,
        std::string printer_id
    ) :
        m_evaluated_presets(evaluated_presets),
        m_runtime(presets),
        m_hw_config(hw_config),
        m_printer_id(std::move(printer_id))
    {}

    /** @brief Tells whether the print preset covers every slot enabled in @p enabled. */
    [[nodiscard]] bool covers(const std::string& print_id, const std::vector<bool>& enabled) const;

    /**
     * @brief Get the print presets covering every slot enabled in @p enabled, as
     * PrintPresetProjectView::items() gives them.
     */
    [[nodiscard]] auto items(const std::vector<bool>& enabled) const
    {
        const PrintPresetProjectView
            prints{m_evaluated_presets, m_runtime, m_hw_config.id, m_printer_id};
        const auto is_covered = [*this, enabled](const auto& item)
        { return covers(item.first.get().id, enabled); };
        return prints.items() | std::views::filter(is_covered);
    }

    /** @brief Tells whether some print preset covers every slot enabled in @p enabled. */
    [[nodiscard]] bool has_common_print(const std::vector<bool>& enabled) const
    {
        return !std::ranges::empty(items(enabled));
    }

    /**
     * @brief Returns the slots which can be enabled together: the ones of @p enabled the print
     * preset @p preferred_print_id covers, otherwise the ones of @p enabled kept in order while
     * they share a print preset, otherwise the first slot with a print preset.
     */
    [[nodiscard]] std::vector<bool>
    combinable(const std::vector<bool>& enabled, const std::string& preferred_print_id) const;

private:
    [[nodiscard]] bool covers_slot(const std::string& print_id, size_t slot_index) const;

    const Domain::Preset::EvaluatedPrinterPresets& m_evaluated_presets;
    const RuntimePresets& m_runtime;
    const Domain::Preset::HwPrinterConfig& m_hw_config;
    const std::string m_printer_id;
};

/**
 * @brief Unified view at material presets either loaded from preset_bundle
 * or loaded into runtime as part of the project. Use `items()` function to get for-range friendly
 * iterator over items of `const EvaluatedMaterialPreset::Preset&` type.
 */
class MaterialPresetProjectView
{
public:
    using ValueParent = Domain::Preset::EvaluatedMaterialPreset;
    using Value = Domain::Preset::EvaluatedMaterialPreset::Preset;

    MaterialPresetProjectView(const Domain::Preset::EvaluatedPrinterPresets& evaluated_presets, const RuntimePresets& runtime, std::string hw_config_id, std::string printer_id, std::string print_id, size_t slot_index) :
        m_evaluated_presets(evaluated_presets),
        m_runtime(runtime),
        m_hw_config_id(std::move(hw_config_id)),
        m_printer_id(std::move(printer_id)),
        m_print_id(std::move(print_id)),
        m_slot_index(slot_index)
    {}

    MaterialPresetProjectView(const Domain::Preset::Bundle& bundle, const RuntimePresets& runtime, std::string hw_config_id, std::string printer_id, std::string print_id, size_t slot_index) :
        MaterialPresetProjectView(bundle.evaluated_presets, runtime, std::move(hw_config_id), std::move(printer_id), std::move(print_id), slot_index)
    {}

    /**
     * @brief Get iterator-like view over material presets.
     * @return For-range iterable of `std::pair<std::ref_wrapper<MaterialPrintPreset::Preset>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * MaterialPresetProjectView view =  ...;
     * for (const auto [material_preset_ref, is_runtime] : view.items()) {
     *     const auto& material_preset = material_preset.get();
     *     // do stuff with material_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto items() const
    {
        const auto bundle_printer = Domain::Preset::find_printer_preset(m_evaluated_presets, m_hw_config_id, m_printer_id);
        const auto bundle_print = bundle_printer ? bundle_printer->find_print_preset_by_id(m_print_id) : nullptr;
        const auto runtime_it = m_runtime.material.find({m_hw_config_id, m_printer_id, m_print_id});

        const auto bundle_span = bundle_print == nullptr ? std::span<const ValueParent>{} : bundle_print->materials.at(m_slot_index);
        const auto runtime_span = runtime_it == m_runtime.material.end() ? std::span<const Value>{} : runtime_it->second.at(m_slot_index);

        auto bundle_view =
            bundle_span | std::views::transform(&Domain::Preset::EvaluatedMaterialPreset::preset);

        return Details::concat_items<Value>(bundle_view, runtime_span);
    }

    /**
     * @brief Get iterator-like view over material MatDbMatchRules (pair of preset_id and the rule).
     * @return For-range interable of `std::pair<std::string, Domain::Preset::MatDbMatchRule>` where
     * `first` is material preset_id that matches matdb record with rule returned as `second`.
     */
    [[nodiscard]] auto match_rules() const
    {
        const auto bundle_printer = Domain::Preset::find_printer_preset(m_evaluated_presets, m_hw_config_id, m_printer_id);
        const auto bundle_print =
            bundle_printer ? bundle_printer->find_print_preset_by_id(m_print_id) : nullptr;
        const auto bundle_span = bundle_print == nullptr ?
            std::span<const ValueParent>{} :
            bundle_print->materials.at(m_slot_index);
        return bundle_span
            | std::views::
                filter([](const ValueParent& material_preset)
                       { return material_preset.mat_db_match_rule.has_value(); })
            | std::views::transform(
                   [](const ValueParent& material_preset)
                       -> std::pair<const Value&, const Domain::Preset::MatDbMatchRule&>
                   { return {material_preset.preset, material_preset.mat_db_match_rule.value()}; }
            );
    }

    [[nodiscard]] const Value* find_with_same_values(const Value& v) const
    {
        return Details::find_with_same_value(items(), v);
    }

    [[nodiscard]] bool has_conflicting_id(const std::string& id) const
    {
        return Details::has_conflicting_id(items(), id);
    }

private:
    const Domain::Preset::EvaluatedPrinterPresets& m_evaluated_presets;
    const RuntimePresets& m_runtime;
    const std::string m_hw_config_id;
    const std::string m_printer_id;
    const std::string m_print_id;
    size_t m_slot_index;
};

/** @brief Returns preset with @p id from preset project @p view, or nullptr. */
template <typename View>
const typename View::Value* find_in_view(const View& view, const std::string& id)
{
    for (const auto& [preset_ref, is_runtime] : view.items()) {
        if (preset_ref.get().id == id)
            return &preset_ref.get();
    }
    return nullptr;
}
}
