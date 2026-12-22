#include "Slic3r/Biz/Preset/ValueMapBuilder.hpp"

namespace Slic3r::Biz::Preset {

void append_value(Expr::ValueMap& values, const char* prefix, const Domain::Preset::HwModel& v)
{
    values[prefix + std::string("model")] = v.model;
    values[prefix + std::string("base_model")] = v.base_model;

}

void append_values(Expr::ValueMap& values, const char* prefix, const Domain::Preset::FeatureValueMap& features)
{
    for (const auto& [k, v] : features)
        append_value(values, prefix + k, v);
}

void append_printer_values(Expr::ValueMap& values, const Domain::Preset::HwPrinterConfig& printer)
{
    append_value(values, "printer.", printer.model);
    append_values(values, "printer.", printer.features);
    append_value(values, "printer.tool_count", printer.tool_count);

    append_feeder_values(values, printer);

    append_sheet_values(values, printer.sheet);
}

void append_feeder_values(Expr::ValueMap& values, const Domain::Preset::HwPrinterConfig& printer)
{
    if (printer.feeders.empty()) {
        append_value(values, "feeder.", Domain::Preset::HwModel{});
        append_value(values, "feeder.single_mode", true);
    } else {
        // At the moment only single feeder is supported
        ASSERT(printer.feeders.size() == 1);

        const auto& feeder = printer.feeders.begin()->second;
        append_value(values, "feeder.", feeder.model);
        // TODO: proper setting
        append_value(values, "feeder.single_mode", false);
    }
}

std::vector<Expr::ValueMap> tool_value_list(const Domain::Preset::HwPrinterConfig& printer)
{
    std::vector<Expr::ValueMap> list;
    list.reserve(printer.tools.size());
    for (const auto& tool : printer.tools)
        append_tool_values(list.emplace_back(), tool);
    return list;
}

std::vector<Expr::ValueMap> feeder_value_list(const Domain::Preset::HwPrinterConfig& printer)
{
    // At the moment only single feeder is supported
    std::vector<Expr::ValueMap> list(1);
    append_feeder_values(list.front(), printer);
    return list;
}

void append_printer_preset_feature_values(
    Expr::ValueMap& values,
    const Domain::Preset::FeatureValueMap& features,
    const Domain::Preset::VendorInfo& vendor_info
)
{
    auto feats = Domain::Preset::build_features(vendor_info.features.presets.printer);
    Domain::Preset::override_features(feats, features);
    append_values(values, "printer.", feats);
}

void append_print_values(
    Expr::ValueMap& values,
    const Domain::ConfigBox& print_preset
)
{
    if (auto it = print_preset.find("layer_height"); it.item) {
        append_value(values, "print.layer_height", it.item->value().get<double>());
    }
}

void append_print_preset_feature_values(
    Expr::ValueMap& values,
    const Domain::Preset::FeatureValueMap& features,
    const Domain::Preset::VendorInfo& vendor_info
)
{
    auto feats = Domain::Preset::build_features(vendor_info.features.presets.print);
    Domain::Preset::override_features(feats, features);
    append_values(values, "print.", feats);
}

void append_tool_values(Expr::ValueMap& values, const Domain::Preset::HwToolConfig& tool)
{
    append_values(values, "tool.", tool.features);
}

void append_sheet_values(Expr::ValueMap& values, const Domain::Preset::HwSheetConfig& sheet)
{
    append_values(values, "sheet.", sheet.features);
    append_value(values, "sheet.type", sheet.type);
}

}


