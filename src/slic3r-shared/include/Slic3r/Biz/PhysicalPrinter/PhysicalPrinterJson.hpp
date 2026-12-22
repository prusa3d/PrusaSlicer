#pragma once

#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterConfig.hpp"

#include <nlohmann/json_fwd.hpp>
#include <tl/expected.hpp>
#include <string>

namespace Slic3r::Biz::PhysicalPrinter {

// Serialization of a persisted physical printer. A Connect printer is stored
// only for what Connect does not report (the sheet in its hw config); the rest
// of it is recreated at runtime.
//
// The on-disk key names match the legacy ConfigBox schema
// (physical_printer_*), so files written by the previous implementation load
// without migration.

nlohmann::ordered_json printer_to_json(const PhysicalPrinterConfig& printer);

tl::expected<PhysicalPrinterConfig, std::string>
printer_from_json(const nlohmann::ordered_json& json);

} // namespace Slic3r::Biz::PhysicalPrinter
