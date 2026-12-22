#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/FileLoadingLogic.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/Preset/Bundle.hpp"

#include <string>
#include <variant>
#include <vector>

using Slic3r::Biz::FileLoadingLogic::clear_remote_bed_files;
namespace Domain = Slic3r::Domain;

namespace {

const std::string remote_texture{"\\\\server\\share\\texture.png"};
const std::string local_model{"C:\\Users\\user\\bed.stl"};

Domain::ConfigPack config_pack_with_bed_files()
{
    Domain::ConfigPackFDM config_pack;
    config_pack.printer.items.opt("bed_custom_texture").set(remote_texture);
    config_pack.printer.items.opt("bed_custom_model").set(local_model);
    return config_pack;
}

std::string printer_value(const Domain::ConfigPack& config_pack, const std::string& key)
{
    return std::get<Domain::ConfigPackFDM>(config_pack).printer.items.opt(key).get<std::string>();
}

} // namespace

TEST_CASE("A project does not keep a bed texture on a network path", "[FileLoadingLogic]")
{
    Domain::ConfigPack config_pack = config_pack_with_bed_files();
    clear_remote_bed_files(config_pack, Domain::Preset::Bundle{});

#ifdef _WIN32
    CHECK(printer_value(config_pack, "bed_custom_texture").empty());
#else
    // Not checked on other platforms.
    CHECK(printer_value(config_pack, "bed_custom_texture") == remote_texture);
#endif
    CHECK(printer_value(config_pack, "bed_custom_model") == local_model);
}

TEST_CASE("A project keeps a bed texture on a network path used by an installed printer preset", "[FileLoadingLogic]")
{
    Domain::Preset::EvaluatedPrinterPreset installed{.preset = {.origin = Domain::Preset::PresetOrigin::User, .id = "printer"}};
    std::get<Domain::PrinterSettings>(installed.preset.values).items.opt("bed_custom_texture").set(remote_texture);
    Domain::Preset::Bundle bundle;
    bundle.evaluated_presets["hw_config"] = std::vector{installed};

    Domain::ConfigPack config_pack = config_pack_with_bed_files();
    clear_remote_bed_files(config_pack, bundle);

    CHECK(printer_value(config_pack, "bed_custom_texture") == remote_texture);
    CHECK(printer_value(config_pack, "bed_custom_model") == local_model);
}
