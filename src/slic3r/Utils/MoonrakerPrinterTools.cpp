///|/ Copyright (c) 2026
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/
// Reading a Klipper printer's tools, as Moonraker reports them, into PrinterTools. Only the JSON and
// the standard library, so the parsing is tested without the rest of the GUI library.
#include "PrinterTools.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

#include <nlohmann/json.hpp>

namespace Slic3r {
namespace printer_tools_detail {

namespace {

using json = nlohmann::json;

// Klipper's word for a tool without filament
const char *const NO_FILAMENT = "---";

std::vector<std::string> words(const std::string &s)
{
    std::vector<std::string> out;
    std::istringstream       in(s);
    for (std::string w; in >> w;)
        out.push_back(w);
    return out;
}

std::string folded(const std::string &s)
{
    std::string out;
    for (unsigned char c : s)
        if (std::isalnum(c))
            out += char(std::tolower(c));
    return out;
}

std::string joined(std::vector<std::string>::const_iterator from, std::vector<std::string>::const_iterator to)
{
    std::string out;
    for (auto it = from; it != to; ++it)
        out += (out.empty() ? "" : " ") + *it;
    return out;
}

// The name's words after leading whole words that spell part, case, spaces and punctuation
// aside ("3D-Fuel" leads "3D-Fuel Pro PCTG" for the vendor "3D Fuel"); all of them when they don't.
std::vector<std::string>::const_iterator after_part(const std::vector<std::string> &name,
                                                    std::vector<std::string>::const_iterator from, const std::string &part)
{
    const std::string p = folded(part);
    if (p.empty())
        return from;
    std::string lead;
    for (auto it = from; it != name.end(); ++it) {
        lead += folded(*it);
        if (lead.size() >= p.size())
            return lead == p ? it + 1 : from;
        if (p.compare(0, lead.size(), lead) != 0)
            return from;
    }
    return from;
}

// A string field of a slot: "" for a missing or null one; false for another type
bool slot_string(const json &slot, const char *key, std::string &out)
{
    out.clear();
    const auto it = slot.find(key);
    if (it == slot.end() || it->is_null())
        return true;
    if (!it->is_string())
        return false;
    out = it->get<std::string>();
    return true;
}

bool is_filament_id(const std::string &id)
{
    return !id.empty() && id.size() <= 64 && std::all_of(id.begin(), id.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '_' || c == '-';
    });
}

} // namespace

std::string klipper_colour_name(const std::string &name, const std::string &vendor, const std::string &material)
{
    const std::vector<std::string> w    = words(name);
    auto                           from = after_part(w, w.begin(), vendor);
    from                                = after_part(w, from, material);
    return joined(from, w.end());
}

std::string klipper_product(const std::string &name, const std::string &vendor)
{
    const std::vector<std::string> w = words(name);
    return joined(after_part(w, w.begin(), vendor), w.end());
}

bool parse_moonraker_json(const std::string &body, PrinterTools &out, bool &named, std::string &error)
{
    out   = {};
    named = false;
    const json reply = json::parse(body, nullptr, /*allow_exceptions*/ false);
    const json *status = nullptr;
    if (reply.is_object()) {
        const auto result = reply.find("result");
        if (result != reply.end() && result->is_object()) {
            const auto it = result->find("status");
            if (it != result->end() && it->is_object())
                status = &*it;
        }
    }
    if (!status) {
        error = reply.is_discarded() ? "the reply isn't JSON" : "the reply has no status of Klipper's objects";
        return false;
    }
    const auto filaments = status->find("filaments");
    if (filaments == status->end() || !filaments->is_object()) {
        error = "Klipper reports no filaments: the printer needs a [filaments] section that tells what each tool holds";
        return false;
    }
    // printer.filaments.slots: each tool's material and the spool named for it; a Klipper without
    // them has printer.filaments.loaded, the materials alone
    const auto slots  = filaments->find("slots");
    const auto loaded = filaments->find("loaded");
    named             = slots != filaments->end() && slots->is_array();
    if (!named && (loaded == filaments->end() || !loaded->is_array())) {
        error = "Klipper's reply doesn't list its tools";
        return false;
    }
    const json &list = named ? *slots : *loaded;

    const json *nozzles = nullptr;
    if (const auto it = status->find("indx_nozzles"); it != status->end() && it->is_object())
        if (const auto n = it->find("nozzles"); n != it->end() && n->is_array())
            nozzles = &*n;

    for (size_t i = 0; i < list.size(); ++i) {
        const int         index     = int(i);
        const std::string tool_label = "tool " + std::to_string(index + 1);
        const auto        skip_tool  = [&](const std::string &why) {
            out.warnings.emplace_back(tool_label + ": " + why + ", skipped");
            out.unreadable.push_back(index);
        };
        PrinterTool t;
        t.extruder_idx = index;
        std::string material, vendor, name, colour, filament_id;
        if (named) {
            const json &slot = list[i];
            if (!slot.is_object()) {
                skip_tool("not an object");
                continue;
            }
            bool ok = slot_string(slot, "material", material);
            for (auto [key, field] : {std::pair<const char *, std::string *>{"vendor", &vendor},
                                      {"name", &name},
                                      {"color", &colour},
                                      {"filament_id", &filament_id}})
                ok = ok && slot_string(slot, key, *field);
            if (!ok) {
                skip_tool("a field isn't a string");
                continue;
            }
        } else if (list[i].is_string()) {
            material = list[i].get<std::string>();
        } else {
            skip_tool("the material isn't a string");
            continue;
        }
        if (nozzles && i < nozzles->size() && (*nozzles)[i].is_object()) {
            const json &nozzle = (*nozzles)[i];
            if (const auto d = nozzle.find("diameter"); d != nozzle.end() && d->is_number())
                t.nozzle_diameter = d->get<double>();
            if (const auto h = nozzle.find("hardened"); h != nozzle.end() && h->is_boolean())
                t.hardened = h->get<bool>();
            if (const auto f = nozzle.find("high_flow"); f != nozzle.end() && f->is_boolean())
                t.high_flow = f->get<bool>();
        }
        t.loaded = !material.empty() && material != NO_FILAMENT;
        if (t.loaded) {
            t.material  = material;
            t.vendor    = vendor;
            t.name      = name;
            t.color     = klipper_colour_name(name, vendor, material);
            t.product   = klipper_product(name, vendor);
            t.color_hex = normalize_color_hex(colour);
            if (t.color_hex.empty() && !colour.empty())
                out.warnings.emplace_back(tool_label + ": color \"" + colour + "\" isn't #RRGGBB, ignored");
            if (is_filament_id(filament_id))
                t.filament_id = filament_id;
        }
        out.tools.emplace_back(std::move(t));
    }
    return true;
}

} // namespace printer_tools_detail
} // namespace Slic3r
