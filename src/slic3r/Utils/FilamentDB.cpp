///|/ Copyright (c) 2026
///|/
///|/ PrusaSlicer Calibration Tools
///|/
#include "FilamentDB.hpp"
#include "Http.hpp"

#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/PrintConfig.hpp"

#include <LocalesUtils.hpp>

#include <boost/log/trivial.hpp>
#include <boost/algorithm/string/case_conv.hpp>
#include <boost/algorithm/string/predicate.hpp>
#include <boost/algorithm/string/trim.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/filesystem.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <mutex>
#include <sstream>
#include <unordered_map>

namespace Slic3r {

std::vector<FilamentDBPreset> parse_filamentdb_bundle(const std::string &ini_content)
{
    std::vector<FilamentDBPreset> presets;
    std::istringstream stream(ini_content);
    std::string line;

    FilamentDBPreset *current = nullptr;

    while (std::getline(stream, line)) {
        boost::algorithm::trim(line);

        // Skip empty lines and comments
        if (line.empty() || line[0] == '#')
            continue;

        // Check for section header [filament:Name]
        if (line.front() == '[' && line.back() == ']') {
            std::string section = line.substr(1, line.size() - 2);
            const std::string prefix = "filament:";

            if (section.compare(0, prefix.size(), prefix) == 0) {
                std::string name = section.substr(prefix.size());
                boost::algorithm::trim(name);

                // Skip internal/abstract presets (PrusaSlicer convention)
                if (!name.empty() && name.front() == '*' && name.back() == '*') {
                    current = nullptr;
                    continue;
                }

                presets.emplace_back();
                current = &presets.back();
                current->name = name;
            } else {
                // Non-filament section — stop tracking
                current = nullptr;
            }
            continue;
        }

        // Parse key = value pairs
        if (current) {
            auto eq_pos = line.find('=');
            if (eq_pos != std::string::npos) {
                std::string key = line.substr(0, eq_pos);
                std::string value = line.substr(eq_pos + 1);
                boost::algorithm::trim(key);
                boost::algorithm::trim(value);

                // Extract vendor and type for metadata
                if (key == "filament_vendor")
                    current->vendor = value;
                else if (key == "filament_type")
                    current->type = value;

                current->config_pairs.emplace_back(std::move(key), std::move(value));
            }
        }
    }

    return presets;
}

// Loads presets parsed from a Filament DB bundle into the filament collection, unselected,
// as the startup import does; a preset of the same name is replaced.
int install_filamentdb_presets(PresetBundle &preset_bundle, const std::vector<FilamentDBPreset> &remote_presets)
{
    int loaded = 0;

    for (const auto &rp : remote_presets) {
        try {
            // Start with default filament config
            DynamicPrintConfig config;
            config.apply(FullPrintConfig::defaults());

            // Apply all key-value pairs from the remote preset
            ConfigSubstitutionContext substitution_ctx(ForwardCompatibilitySubstitutionRule::Enable);
            for (const auto &[key, value] : rp.config_pairs) {
                try {
                    config.set_deserialize(key, value, substitution_ctx);
                } catch (const std::exception &) {
                    // Skip unknown or invalid keys — the remote may have
                    // keys from a newer PrusaSlicer version
                    BOOST_LOG_TRIVIAL(trace) << "FilamentDB: Skipping unknown key '"
                                             << key << "' for preset '" << rp.name << "'";
                }
            }

            // Normalize the config (e.g. set extruder to 0 for single-extruder)
            Preset::normalize(config);

            // Load the preset into the filament collection.
            // Pass config by const-ref so the overload that merges with
            // default_preset().config is used — this ensures all required
            // keys exist and prevents null-dereference in the filament tab UI.
            preset_bundle.filaments.load_preset(
                "",
                rp.name,
                config,
                false  // don't select
            );

            BOOST_LOG_TRIVIAL(debug) << "FilamentDB: Loaded preset '" << rp.name << "'";
            ++loaded;

        } catch (const std::exception &ex) {
            BOOST_LOG_TRIVIAL(warning) << "FilamentDB: Failed to load preset '"
                                       << rp.name << "': " << ex.what();
        }
    }

    return loaded;
}

int load_filaments_from_filamentdb(
    PresetBundle &preset_bundle,
    const std::string &api_url,
    std::string &error_message)
{
    // Build the endpoint URL
    std::string url = api_url;
    // Ensure trailing slash
    if (!url.empty() && url.back() != '/')
        url += '/';
    url += "api/filaments/prusaslicer";

    BOOST_LOG_TRIVIAL(info) << "FilamentDB: Fetching presets from " << url;

    std::string response_body;
    bool success = false;

    auto http = Http::get(std::move(url));

    http.on_error([&](std::string body, std::string error, unsigned status) {
        BOOST_LOG_TRIVIAL(warning) << "FilamentDB: HTTP error: " << error
                                   << " (status " << status << ")";
        error_message = "FilamentDB connection failed: " + error;
        if (status > 0)
            error_message += " (HTTP " + std::to_string(status) + ")";
    })
    .on_complete([&](std::string body, unsigned status) {
        if (status != 200) {
            error_message = "FilamentDB returned HTTP " + std::to_string(status);
            BOOST_LOG_TRIVIAL(warning) << error_message;
            return;
        }
        response_body = std::move(body);
        success = true;
    })
    .perform_sync();

    if (!success)
        return -1;

    // The printer list for calibration lookups and NFC scans, fetched here while
    // startup is blocking on Filament DB anyway (only once the server answered).
    refresh_filamentdb_printer_cache(api_url);

    // Parse the INI bundle
    auto remote_presets = parse_filamentdb_bundle(response_body);

    if (remote_presets.empty()) {
        BOOST_LOG_TRIVIAL(info) << "FilamentDB: No filament presets found in response";
        return 0;
    }

    BOOST_LOG_TRIVIAL(info) << "FilamentDB: Parsed " << remote_presets.size() << " presets";

    const int loaded = install_filamentdb_presets(preset_bundle, remote_presets);
    BOOST_LOG_TRIVIAL(info) << "FilamentDB: Successfully loaded " << loaded << " presets";
    return loaded;
}

// GET a URL and capture the status/body/transport error. Bounded: these run on the
// GUI thread (printer switch) and the scan worker, and Http has no total timeout
// by default. A set `cancel` flag aborts the request within about a second.
static void http_get(const std::string &url, unsigned &status, std::string &body, std::string &error,
                     const std::atomic<bool> *cancel = nullptr)
{
    status = 0;
    body.clear();
    error.clear();
    auto http = Http::get(url);
    if (cancel != nullptr)
        http.on_progress([cancel](Http::Progress, bool &abort) {
            if (cancel->load())
                abort = true;
        });
    http.timeout_connect(5)
        .timeout_max(10)
        .on_complete([&](std::string b, unsigned st) {
            status = st;
            body   = std::move(b);
        })
        .on_error([&](std::string b, std::string err, unsigned st) {
            status = st;
            body   = std::move(b);
            error  = std::move(err);
        })
        .perform_sync();
}

int add_filamentdb_presets(PresetBundle &preset_bundle, const std::vector<FilamentDBPreset> &presets)
{
    if (presets.empty())
        return 0;
    PresetCollection &fil = preset_bundle.filaments;
    // Inserting a preset unselected doesn't move the collection's selected index, so a name that
    // sorts before the edited preset's shifts the selection: keep the edited preset's name and its
    // unsaved edits, to put both back
    const std::string  edited    = fil.get_selected_preset_name();
    const bool         had_edits = fil.current_is_dirty();
    DynamicPrintConfig edits;
    if (had_edits)
        edits = fil.get_edited_preset().config;
    preset_bundle.cache_extruder_filaments_names();

    const int installed = install_filamentdb_presets(preset_bundle, presets);
    if (installed > 0) {
        // The same preset again, before anything repairs the shifted index with another one
        fil.select_preset_by_name(edited, true);
        preset_bundle.reset_extruder_filaments();
        preset_bundle.update_filaments_compatible(PresetSelectCompatibleType::Never);
    }
    // The edits go back only onto the preset they were made to
    if (had_edits && fil.get_selected_preset_name() == edited && fil.get_edited_preset().config != edits) {
        fil.get_edited_preset().config = std::move(edits);
        fil.update_dirty();
    }
    return installed;
}

FilamentDBPresetFetch fetch_filamentdb_presets_by_ids(PresetBundle &preset_bundle, const std::string &api_url,
                                                     const std::vector<std::string> &filament_ids)
{
    FilamentDBPresetFetch out;
    std::string           ids;
    for (const std::string &id : filament_ids)
        if (filamentdb_detail::is_object_id(id) && ids.find(id) == std::string::npos)
            ids += (ids.empty() ? "" : ",") + id;
    if (ids.empty() || api_url.empty())
        return out;

    std::string url = api_url;
    if (url.back() != '/')
        url += '/';
    url += "api/filaments/prusaslicer?ids=" + ids;
    BOOST_LOG_TRIVIAL(info) << "FilamentDB: Fetching presets (GET " << url << ")";

    unsigned    status = 0;
    std::string body, error;
    http_get(url, status, body, error);
    if (status != 200) {
        out.error = status == 0 ? error : "HTTP " + std::to_string(status);
        BOOST_LOG_TRIVIAL(warning) << "FilamentDB: Fetching presets failed: " << out.error;
        return out;
    }
    out.ok = true;
    // Only presets this computer doesn't have: one of the same name is the user's, or already a
    // copy of this filament's, and stays as it is
    std::vector<FilamentDBPreset> missing;
    for (FilamentDBPreset &rp : parse_filamentdb_bundle(body)) {
        if (preset_bundle.filaments.find_preset(rp.name, false) != nullptr) {
            BOOST_LOG_TRIVIAL(info) << "FilamentDB: Not replacing the installed preset '" << rp.name << "'";
            continue;
        }
        missing.emplace_back(std::move(rp));
    }
    out.installed = add_filamentdb_presets(preset_bundle, missing);
    return out;
}

FilamentCalibration fetch_filament_calibration(
    const std::string &api_url,
    const FilamentCalibrationRequest &request)
{
    // The id first: it is the only key a per-nozzle preset ("<name> 0.4 Brass") and a
    // renamed preset share with their record, and it is authoritative server-side. The
    // id is DB-instance-specific, so a server that doesn't know it ("Filament not
    // found") gets the name instead.
    std::vector<std::string> keys;
    if (!request.filament_id.empty())
        keys.push_back(request.filament_id);
    if (!request.filament_name.empty() && request.filament_name != request.filament_id)
        keys.push_back(request.filament_name);

    for (const std::string &key : keys) {
        const std::string url = filamentdb_detail::calibration_url(api_url, key, request);
        BOOST_LOG_TRIVIAL(info) << "FilamentDB: Fetching calibration (GET " << url << ")";

        unsigned    status = 0;
        std::string body, error;
        http_get(url, status, body, error);
        if (status == 0) {
            // No answer at all: the caller stops asking this server
            BOOST_LOG_TRIVIAL(debug) << "FilamentDB: Calibration fetch failed: " << error;
            FilamentCalibration result;
            result.unreachable = true;
            return result;
        }
        if (status == 200) {
            FilamentCalibration result = filamentdb_detail::parse_calibration_response(body);
            BOOST_LOG_TRIVIAL(info) << "FilamentDB: Calibration for '" << key
                                    << "' @ " << request.nozzle_diameter << "mm"
                                    << (request.high_flow ? " HF" : "") << ":"
                                    << " PA=" << result.pressure_advance
                                    << " MVS=" << result.max_volumetric_speed
                                    << " EM=" << result.extrusion_multiplier
                                    << " nozzle='" << result.nozzle_name << "'"
                                    << " printer='" << result.printer << "'";
            return result;
        }
        BOOST_LOG_TRIVIAL(debug) << "FilamentDB: No calibration for '" << key << "' (HTTP "
                                 << status << (error.empty() ? "" : ", " + error) << ")";
        // Only an unknown filament is worth retrying under the next key; "no
        // calibration for this nozzle" is the same answer for either key.
        const bool unknown_filament = status == 404 &&
            boost::algorithm::starts_with(filamentdb_detail::extract_json_string(body, "error"), "Filament not found");
        if (!unknown_filament)
            break;
    }
    return {};
}

bool fetch_filamentdb_printers(
    const std::string &api_url,
    std::vector<FilamentDBPrinter> &out,
    std::string &error_message,
    const std::atomic<bool> *cancel)
{
    out.clear();
    error_message.clear();
    std::string url = api_url;
    if (!url.empty() && url.back() != '/')
        url += '/';
    url += "api/printers";

    unsigned    status = 0;
    std::string body, error;
    http_get(url, status, body, error, cancel);
    if (status != 200) {
        error_message = !error.empty()          ? error :
                        cancel && cancel->load() ? std::string("cancelled") :
                                                   "HTTP " + std::to_string(status);
        BOOST_LOG_TRIVIAL(debug) << "FilamentDB: printer list failed: " << error_message;
        return false;
    }
    if (!filamentdb_detail::parse_printers_json(body, out)) {
        error_message = "unexpected printer list";
        return false;
    }
    return true;
}

namespace {
struct PrinterCache
{
    std::mutex                     mutex;
    std::string                    url;
    std::vector<FilamentDBPrinter> printers;
    bool                           have = false;
};
PrinterCache &printer_cache()
{
    static PrinterCache cache;
    return cache;
}
std::string cache_key(std::string url)
{
    while (!url.empty() && url.back() == '/')
        url.pop_back();
    return url;
}
} // namespace

void filamentdb_detail::store_printer_cache(const std::string &api_url, std::vector<FilamentDBPrinter> printers)
{
    PrinterCache               &cache = printer_cache();
    std::lock_guard<std::mutex> lock(cache.mutex);
    cache.url      = cache_key(api_url);
    cache.printers = std::move(printers);
    cache.have     = true;
}

bool refresh_filamentdb_printer_cache(const std::string &api_url, const std::atomic<bool> *cancel)
{
    std::vector<FilamentDBPrinter> printers;
    std::string                    error;
    if (!fetch_filamentdb_printers(api_url, printers, error, cancel)) {
        BOOST_LOG_TRIVIAL(info) << "FilamentDB: printer list not refreshed: " << error;
        return false;
    }
    BOOST_LOG_TRIVIAL(info) << "FilamentDB: " << printers.size() << " printer(s) cached";
    filamentdb_detail::store_printer_cache(api_url, std::move(printers));
    return true;
}

bool cached_filamentdb_printers(const std::string &api_url, std::vector<FilamentDBPrinter> &out)
{
    PrinterCache               &cache = printer_cache();
    std::lock_guard<std::mutex> lock(cache.mutex);
    if (!cache.have || cache.url != cache_key(api_url))
        return false;
    out = cache.printers;
    return true;
}

SlicerPrinterIdentity slicer_printer_identity(const PresetBundle &bundle)
{
    SlicerPrinterIdentity identity;
    if (bundle.physical_printers.has_selection())
        identity.physical_printer = bundle.physical_printers.get_selected_printer_name();
    // The preset, then every ancestor up to its system preset: a hand-edited
    // `inherits` can chain through user presets before reaching one.
    for (const Preset *p = &bundle.printers.get_edited_preset(); p != nullptr && identity.preset_names.size() < 16;
         p = bundle.printers.get_preset_parent(*p)) {
        if (std::find(identity.preset_names.begin(), identity.preset_names.end(), p->name) != identity.preset_names.end())
            break; // a cycle
        identity.preset_names.push_back(p->name);
    }
    return identity;
}

FilamentCalibration lookup_filament_calibration(
    const std::string &api_url,
    const FilamentCalibrationLookup &lookup)
{
    const std::string                    hint_text = boost::algorithm::trim_copy(lookup.nozzle_hint);
    const filamentdb_detail::NozzleHint hint      = filamentdb_detail::parse_nozzle_hint(hint_text);
    if (hint.valid() && !filamentdb_detail::hint_matches_nozzle(hint, lookup.nozzle_diameter, lookup.high_flow)) {
        // The preset is tuned for another nozzle, and its sync-back is routed by the
        // hint: reading this nozzle's row into it would write that row's values onto
        // the hinted nozzle on the next save.
        BOOST_LOG_TRIVIAL(info) << "FilamentDB: '" << lookup.filament_name << "' is for the "
                                << hint_text << " nozzle; not reading calibration for "
                                << lookup.nozzle_diameter << "mm" << (lookup.high_flow ? " HF" : "");
        return {};
    }

    // Without the printer list a row on another printer's nozzle can't be told
    // apart, so no list means no lookup. The list comes from the cache: this runs
    // on the GUI thread and must not wait on another request for it.
    std::vector<FilamentDBPrinter> printers;
    if (!cached_filamentdb_printers(api_url, printers)) {
        BOOST_LOG_TRIVIAL(info) << "FilamentDB: calibration skipped, no printer list from " << api_url;
        return {};
    }
    const FilamentDBPrinter *ours = filamentdb_detail::resolve_printer(printers, lookup.printer);
    // Same size and flow but another nozzle ("0.4 Tungsten Carbide HF" on a printer
    // whose 0.4 HF nozzle is "Other"): nozzle_type is only a preference server-side,
    // so the answer could be this printer's other nozzle. Don't ask.
    if (ours != nullptr && filamentdb_detail::nozzle_types_conflict(
            hint.type, filamentdb_detail::installed_nozzle_type(*ours, lookup.nozzle_diameter, lookup.high_flow))) {
        BOOST_LOG_TRIVIAL(info) << "FilamentDB: '" << lookup.filament_name << "' is for the "
                                << hint_text << " nozzle; " << ours->name << " has another";
        return {};
    }

    FilamentCalibrationRequest request;
    request.filament_id     = lookup.filament_id;
    // The calibration endpoint has no base-name fallback, so a per-nozzle preset
    // without a (known) id is looked up by its record's name.
    request.filament_name   = filamentdb_detail::strip_nozzle_suffix(lookup.filament_name, hint_text);
    request.nozzle_diameter = lookup.nozzle_diameter;
    request.high_flow       = lookup.high_flow;
    request.nozzle_type     = hint.type;
    // The resolved id is authoritative server-side. Unresolved, send the slicer's own
    // name: the server then prefers rows not scoped to any printer.
    std::string printer_name;
    if (ours != nullptr) {
        request.printer = ours->id;
        printer_name    = ours->name;
    } else {
        printer_name = !lookup.printer.physical_printer.empty() ? lookup.printer.physical_printer :
                       !lookup.printer.preset_names.empty()      ? lookup.printer.preset_names.front() :
                                                                   std::string();
        request.printer = printer_name;
    }

    FilamentCalibration cal = fetch_filament_calibration(api_url, request);
    if (cal.found && filamentdb_detail::calibration_from_other_printer(cal, printers, ours, printer_name)) {
        BOOST_LOG_TRIVIAL(info) << "FilamentDB: ignoring calibration for '" << lookup.filament_name
                                << "' tuned on another printer (nozzle '" << cal.nozzle_name
                                << "', printer '" << cal.printer << "')";
        return {};
    }
    // The same soft type filter, seen from the answer: a row on a known nozzle of
    // another type than the hint's isn't this preset's.
    if (cal.found && filamentdb_detail::nozzle_types_conflict(
            hint.type, filamentdb_detail::nozzle_type_by_name(printers, cal.nozzle_name, ours))) {
        BOOST_LOG_TRIVIAL(info) << "FilamentDB: ignoring calibration for '" << lookup.filament_name
                                << "' on nozzle '" << cal.nozzle_name << "', not a " << hint.type;
        return {};
    }
    return cal;
}

void apply_filament_calibration(DynamicPrintConfig &config, const FilamentCalibration &cal, PACalibrationCommand pa_cmd)
{
    if (cal.max_volumetric_speed >= 0)
        config.set_key_value("filament_max_volumetric_speed", new ConfigOptionFloats({cal.max_volumetric_speed}));
    if (cal.extrusion_multiplier >= 0)
        config.set_key_value("extrusion_multiplier", new ConfigOptionFloats({cal.extrusion_multiplier}));
    if (cal.retract_length >= 0)
        config.set_key_value("filament_retract_length", new ConfigOptionFloatsNullable({cal.retract_length}));
    if (cal.retract_speed >= 0)
        config.set_key_value("filament_retract_speed", new ConfigOptionFloatsNullable({cal.retract_speed}));
    if (cal.retract_lift >= 0)
        config.set_key_value("filament_retract_lift", new ConfigOptionFloatsNullable({cal.retract_lift}));
    if (cal.pressure_advance >= 0) {
        auto *gcode = config.option<ConfigOptionStrings>("start_filament_gcode");
        if (gcode && !gcode->values.empty())
            gcode->values[0] = apply_pressure_advance_to_start_gcode(gcode->values[0], pa_cmd, cal.pressure_advance);
    }
}

std::vector<std::string> apply_filament_calibrations(
    PresetBundle &bundle,
    const FilamentCalibrationSource &source,
    const std::vector<int> &extruders)
{
    const DynamicPrintConfig &printer   = bundle.printers.get_edited_preset().config;
    const auto               *diameters = printer.option<ConfigOptionFloats>("nozzle_diameter");
    if (!diameters || diameters->values.empty())
        return {};

    // The pressure advance command the edited printer understands, chosen as the PA calibration
    // tools choose it
    GCodeFlavor flavor = gcfRepRapFirmware;
    std::string printer_notes;
    if (const auto *fo = printer.option<ConfigOptionEnum<GCodeFlavor>>("gcode_flavor"))
        flavor = fo->value;
    if (const auto *no = printer.option<ConfigOptionString>("printer_notes"))
        printer_notes = no->value;
    const PACalibrationCommand pa_cmd = select_pa_command(flavor, printer_notes);

    std::vector<int> idxs = extruders;
    if (idxs.empty())
        for (size_t i = 0; i < bundle.extruders_filaments.size(); ++i)
            idxs.push_back(int(i));

    // A preset holds one calibration, whichever extruders share it: that of the first of them,
    // also when a later one is asked for. Otherwise selecting the preset for a second extruder
    // with another nozzle would change what the first one prints with.
    const auto first_extruder_with = [&bundle](const std::string &name) {
        size_t i = 0;
        while (bundle.extruders_filaments[i].get_selected_preset_name() != name)
            ++i;
        return i;
    };

    const auto *high_flow = printer.option<ConfigOptionBools>("nozzle_high_flow");
    const SlicerPrinterIdentity printer_identity = slicer_printer_identity(bundle);

    std::vector<std::string> asked;
    std::vector<std::string> calibrated;
    for (const int idx : idxs) {
        if (idx < 0 || size_t(idx) >= bundle.extruders_filaments.size())
            continue;
        const std::string name = bundle.extruders_filaments[idx].get_selected_preset_name();
        if (name.empty() || std::find(asked.begin(), asked.end(), name) != asked.end())
            continue;
        const size_t first    = first_extruder_with(name);
        const double diameter = diameters->get_at(first);
        if (diameter <= 0)
            continue;
        // The stored preset, not the edited copy that stands in for the selected one
        Preset *stored = bundle.filaments.find_preset(name, false, false);
        if (!stored)
            continue;
        asked.push_back(name);

        // Addressed by its stable id (a per-nozzle "<name> 0.4 Brass" preset has no record under its
        // own name) and scoped by the nozzle's high-flow state and the printer, so another machine's
        // row can't answer it
        FilamentCalibrationLookup lookup;
        lookup.filament_name = name;
        if (const auto *id = stored->config.option<ConfigOptionString>("filamentdb_id"))
            lookup.filament_id = id->value;
        lookup.nozzle_hint     = filamentdb_detail::nozzle_hint(stored->config);
        lookup.nozzle_diameter = diameter;
        lookup.high_flow       = high_flow != nullptr && !high_flow->values.empty() && high_flow->get_at(first) != 0;
        lookup.printer         = printer_identity;

        const FilamentCalibration cal = source(lookup);
        if (cal.unreachable)
            break;
        if (!cal.found)
            continue;
        apply_filament_calibration(stored->config, cal, pa_cmd);
        if (Preset &edited = bundle.filaments.get_edited_preset(); edited.name == name)
            apply_filament_calibration(edited.config, cal, pa_cmd);
        calibrated.push_back(name);
    }
    return calibrated;
}

// Escape a string for JSON (handles quotes, backslashes, control chars)
static std::string json_escape(const std::string &s)
{
    std::string out;
    out.reserve(s.size() + 4);
    for (char c : s) {
        switch (c) {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n";  break;
        case '\r': out += "\\r";  break;
        case '\t': out += "\\t";  break;
        default:   out += c;      break;
        }
    }
    return out;
}

// Internal helper: do a single HTTP request and capture the status/body/error.
struct HttpAttempt {
    int         status = 0;
    std::string body;
    std::string transport_error; // non-empty if the request didn't even complete
    bool        ok() const { return status >= 200 && status < 300; }
};

static HttpAttempt http_post_json(const std::string &url, const std::string &json)
{
    HttpAttempt r;
    auto http = Http::post(url);
    http.header("Content-Type", "application/json")
        .set_post_body(json)
        .on_complete([&](std::string body, unsigned status) {
            r.status = static_cast<int>(status);
            r.body = std::move(body);
        })
        .on_error([&](std::string body, std::string err, unsigned status) {
            r.status = static_cast<int>(status);
            r.body = std::move(body);
            r.transport_error = std::move(err);
        })
        .perform_sync();
    BOOST_LOG_TRIVIAL(debug) << "FilamentDB POST " << url
                             << " -> " << r.status
                             << (r.transport_error.empty() ? "" : (" transport=" + r.transport_error));
    return r;
}

// Extract a top-level JSON string value for `key` from `body`. Hand-rolled (the
// same no-dependency approach as extract_double above) — handles \" / \\ / \n /
// \t / \r escapes and stops at the first unescaped quote. Returns "" if the key
// is absent or its value is null / non-string.
std::string filamentdb_detail::extract_json_string(const std::string &body, const std::string &key)
{
    auto is_ws = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; };
    // Match the key as a quoted token, then require a ':' with optional whitespace
    // on EITHER side — robust to pretty-printed JSON ("key" : "v" / "key":\n"v").
    // Including both quotes in the needle also guards against a suffix false-match
    // (searching "name" must not hit inside "matchedName").
    const std::string needle = "\"" + key + "\"";
    size_t pos = 0;
    for (;;) {
        pos = body.find(needle, pos);
        if (pos == std::string::npos) return {};
        size_t p = pos + needle.size();
        while (p < body.size() && is_ws(body[p])) ++p;
        if (p < body.size() && body[p] == ':') { pos = p + 1; break; }
        // The token matched but isn't a key here (e.g. it's a string value equal
        // to the key) — keep scanning.
        pos += needle.size();
    }
    while (pos < body.size() && is_ws(body[pos])) ++pos;
    if (pos >= body.size() || body[pos] != '"') return {}; // null / number / missing value
    ++pos; // step past the opening quote
    std::string out;
    while (pos < body.size()) {
        const char c = body[pos++];
        if (c == '\\' && pos < body.size()) {
            const char e = body[pos++];
            switch (e) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            default:  out += e;    break; // covers \" \\ \/ and anything else literally
            }
        } else if (c == '"') {
            break;
        } else {
            out += c;
        }
    }
    return out;
}
// Bring the detail-namespace helper into Slic3r scope so the file-local helpers
// below (and the sync functions) can call it unqualified. It's declared in the
// header (filamentdb_detail namespace) for unit testing.
using filamentdb_detail::extract_json_string;

// Build the {"name":...,"config":{...}} sync body from a preset's config. Every
// key in config.keys() is serialized — including the registered filamentdb_id, so
// the stable id rides along automatically with no special-casing here.
static std::string build_sync_body(const std::string &name, const DynamicPrintConfig &config)
{
    std::string body = "{\"name\":\"" + json_escape(name) + "\",\"config\":{";
    bool first = true;
    for (const std::string &key : config.keys()) {
        if (!first) body += ',';
        body += "\"" + json_escape(key) + "\":\"" + json_escape(config.opt_serialize(key)) + "\"";
        first = false;
    }
    body += "}}";
    return body;
}

// Minimal id-addressed body for a PURE RENAME: only the target name plus the
// filamentdb_id (present solely to satisfy the server's non-empty-config guard).
// None of the mapped calibration/structured keys are included, so the server
// rewrites only the record's name and leaves its saved settings/calibration
// intact (#36 Phase 2 "rename the DB record only").
static std::string build_rename_body(const std::string &name, const std::string &filament_id)
{
    return "{\"name\":\"" + json_escape(name) + "\",\"config\":{\"filamentdb_id\":\""
         + json_escape(filament_id) + "\"}}";
}

// Populate matched_by/matched_name/matched_id on a SUCCESS (2xx) result from the
// server's response body (#867: matchedBy/matchedName/filamentId). Lets the GUI
// re-stamp a name-matched preset with the resolved id.
static void parse_match_fields(FilamentDBSyncResult &result, const std::string &body)
{
    result.matched_by   = extract_json_string(body, "matchedBy");
    result.matched_name = extract_json_string(body, "matchedName");
    if (result.matched_id.empty())
        result.matched_id = extract_json_string(body, "filamentId");
}

namespace filamentdb_detail {

bool is_object_id(const std::string &id)
{
    return id.size() == 24 && std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isxdigit(c) != 0; });
}

std::string config_first_string(const DynamicPrintConfig &cfg, const char *key)
{
    const ConfigOption *opt = cfg.option(key);
    if (opt == nullptr)
        return {};
    if (auto *s = dynamic_cast<const ConfigOptionString *>(opt))
        return s->value;
    if (auto *ss = dynamic_cast<const ConfigOptionStrings *>(opt))
        return ss->values.empty() ? std::string() : ss->values.front();
    return {};
}

std::vector<FilamentDBCandidate> bundle_to_candidates(const std::string &ini_content)
{
    // A multi-nozzle filament exports as several sections ("<base> <Ø type>") that
    // all carry the same filamentdb_id. De-dupe by id and keep the SHORTEST name
    // (the base — the per-nozzle suffix only ever lengthens it) as the display
    // label. Sections without a filamentdb_id are skipped (can't link without a
    // stable id). Insertion order (bundle order, i.e. name-sorted server-side) is
    // preserved for the first occurrence of each id.
    std::vector<FilamentDBCandidate> out;
    std::unordered_map<std::string, size_t> id_index;
    for (const FilamentDBPreset &p : parse_filamentdb_bundle(ini_content)) {
        std::string id;
        for (const auto &kv : p.config_pairs)
            if (kv.first == "filamentdb_id") { id = kv.second; break; }
        if (id.empty())
            continue;

        auto it = id_index.find(id);
        if (it == id_index.end()) {
            id_index.emplace(id, out.size());
            out.push_back(FilamentDBCandidate{ id, p.name, p.vendor, p.type });
        } else {
            // Same filament across per-nozzle sections: keep the shortest name (the
            // base), and backfill vendor/type from any section that carries them (a
            // per-nozzle variant may inherit and omit them).
            FilamentDBCandidate &c = out[it->second];
            if (p.name.size() < c.name.size()) c.name = p.name;
            if (c.vendor.empty() && !p.vendor.empty()) c.vendor = p.vendor;
            if (c.type.empty()   && !p.type.empty())   c.type   = p.type;
        }
    }
    return out;
}

// Trimmed, ASCII-lowercased: the server's "ignoring case and surrounding spaces".
static std::string fold(const std::string &s)
{
    return boost::algorithm::to_lower_copy(boost::algorithm::trim_copy(s));
}

NozzleHint parse_nozzle_hint(const std::string &hint_in)
{
    NozzleHint  out;
    std::string hint = boost::algorithm::trim_copy(hint_in);
    // " HF" tail, case-insensitive like the server's / HF$/i.
    if (hint.size() > 3 && boost::algorithm::iends_with(hint, " HF")) {
        out.high_flow = true;
        hint          = boost::algorithm::trim_copy(hint.substr(0, hint.size() - 3));
    }
    const size_t      space  = hint.find(' ');
    const std::string number = hint.substr(0, space);
    // Digits with at most one point, checked up front: the parser leaves its result
    // unset when nothing parses.
    const bool numeric = !number.empty() && number != "." &&
        std::all_of(number.begin(), number.end(), [](char c) { return (c >= '0' && c <= '9') || c == '.'; }) &&
        std::count(number.begin(), number.end(), '.') <= 1;
    const double d = numeric ? string_to_double_decimal_point(number) : 0.;
    if (std::isfinite(d) && d > 0) {
        out.diameter = d;
        if (space != std::string::npos)
            out.type = boost::algorithm::trim_copy(hint.substr(space + 1));
    } else {
        out.high_flow = false;
    }
    return out;
}

std::string nozzle_hint(const DynamicPrintConfig &cfg)
{
    if (const auto *opt = dynamic_cast<const ConfigOptionString *>(cfg.option("filamentdb_nozzle")))
        return boost::algorithm::trim_copy(opt->value);
    return {};
}

bool hint_matches_nozzle(const NozzleHint &hint, double nozzle_diameter, bool high_flow)
{
    return hint.valid() && std::abs(hint.diameter - nozzle_diameter) < 0.001 && hint.high_flow == high_flow;
}

std::string strip_nozzle_suffix(const std::string &preset_name, const std::string &hint_in)
{
    const std::string hint = boost::algorithm::trim_copy(hint_in);
    if (hint.empty() || preset_name.size() <= hint.size() + 1 ||
        !boost::algorithm::ends_with(preset_name, " " + hint))
        return preset_name;
    // The raw slice, not trimmed: the server resolves the exact stored spelling
    // first (GH #1116), so "X " and "X" stay distinct.
    const std::string base = preset_name.substr(0, preset_name.size() - hint.size() - 1);
    return boost::algorithm::trim_copy(base).empty() ? preset_name : base;
}

std::string calibration_url(const std::string &api_url, const std::string &key,
                            const FilamentCalibrationRequest &request)
{
    std::string url = api_url;
    if (!url.empty() && url.back() != '/')
        url += '/';
    url += "api/filaments/" + Http::url_encode(key) + "/calibration"
         + "?nozzle_diameter=" + float_to_string_decimal_point(request.nozzle_diameter)
         + "&high_flow=" + (request.high_flow ? "1" : "0");
    if (!request.nozzle_type.empty())
        url += "&nozzle_type=" + Http::url_encode(request.nozzle_type);
    if (!request.printer.empty())
        url += "&printer=" + Http::url_encode(request.printer);
    return url;
}

FilamentCalibration parse_calibration_response(const std::string &body)
{
    FilamentCalibration out;
    try {
        const nlohmann::json j = nlohmann::json::parse(body);
        if (!j.is_object())
            return out;
        auto string_at = [](const nlohmann::json &obj, const char *key) -> std::string {
            const auto it = obj.find(key);
            return it != obj.end() && it->is_string() ? it->get<std::string>() : std::string();
        };
        out.printer = string_at(j, "printer");
        if (const auto nz = j.find("nozzle"); nz != j.end() && nz->is_object())
            out.nozzle_name = string_at(*nz, "name");
        if (const auto cal = j.find("calibration"); cal != j.end() && cal->is_object()) {
            auto number_at = [&cal](const char *key) -> double {
                const auto it = cal->find(key);
                return it != cal->end() && it->is_number() ? it->get<double>() : -1.;
            };
            out.pressure_advance     = number_at("pressureAdvance");
            out.max_volumetric_speed = number_at("maxVolumetricSpeed");
            out.extrusion_multiplier = number_at("extrusionMultiplier");
            out.retract_length       = number_at("retractLength");
            out.retract_speed        = number_at("retractSpeed");
            out.retract_lift         = number_at("retractLift");
        }
        out.found = true;
    } catch (const std::exception &ex) {
        BOOST_LOG_TRIVIAL(warning) << "FilamentDB: unreadable calibration response: " << ex.what();
    }
    return out;
}

bool parse_printers_json(const std::string &body, std::vector<FilamentDBPrinter> &out)
{
    out.clear();
    nlohmann::json j;
    try {
        j = nlohmann::json::parse(body);
    } catch (const std::exception &) {
        return false;
    }
    if (!j.is_array())
        return false;
    auto string_at = [](const nlohmann::json &obj, const char *key) -> std::string {
        const auto it = obj.find(key);
        return it != obj.end() && it->is_string() ? it->get<std::string>() : std::string();
    };
    auto is_trashed = [](const nlohmann::json &obj) {
        const auto it = obj.find("_deletedAt");
        return it != obj.end() && !it->is_null();
    };
    for (const nlohmann::json &p : j) {
        if (!p.is_object() || is_trashed(p))
            continue;
        FilamentDBPrinter printer;
        printer.id   = string_at(p, "_id");
        printer.name = string_at(p, "name");
        if (printer.id.empty() || printer.name.empty())
            continue;
        if (const auto nozzles = p.find("installedNozzles"); nozzles != p.end() && nozzles->is_array()) {
            for (const nlohmann::json &n : *nozzles) {
                // A bare id is an unpopulated ref: nothing to match on.
                if (!n.is_object() || is_trashed(n))
                    continue;
                FilamentDBNozzle nozzle;
                nozzle.id   = string_at(n, "_id");
                nozzle.name = string_at(n, "name");
                nozzle.type = string_at(n, "type");
                if (const auto d = n.find("diameter"); d != n.end() && d->is_number())
                    nozzle.diameter = d->get<double>();
                if (const auto hf = n.find("highFlow"); hf != n.end() && hf->is_boolean())
                    nozzle.high_flow = hf->get<bool>();
                printer.nozzles.push_back(std::move(nozzle));
            }
        }
        out.push_back(std::move(printer));
    }
    return true;
}

const FilamentDBPrinter *resolve_printer(const std::vector<FilamentDBPrinter> &printers,
                                         const SlicerPrinterIdentity &identity)
{
    // The one printer whose folded name passes `test`; nullptr for none or a tie.
    auto unique = [&printers](auto &&test) -> const FilamentDBPrinter * {
        const FilamentDBPrinter *found = nullptr;
        for (const FilamentDBPrinter &p : printers)
            if (test(fold(p.name))) {
                if (found != nullptr)
                    return nullptr;
                found = &p;
            }
        return found;
    };

    if (!identity.physical_printer.empty()) {
        for (const FilamentDBPrinter &p : printers)
            if (p.name == identity.physical_printer)
                return &p;
        const std::string wanted = fold(identity.physical_printer);
        if (const FilamentDBPrinter *p = unique([&](const std::string &n) { return n == wanted; }))
            return p;
    }

    for (const std::string &preset_name : identity.preset_names) {
        if (preset_name.empty())
            continue;
        for (const FilamentDBPrinter &p : printers)
            if (p.name == preset_name)
                return &p;
        const std::string preset = fold(preset_name);
        // The longest printer name that starts the preset name at a word boundary.
        size_t best = 0;
        for (const FilamentDBPrinter &p : printers) {
            const std::string n = fold(p.name);
            if (!n.empty() && n.size() > best && boost::algorithm::starts_with(preset, n) &&
                (preset.size() == n.size() || preset[n.size()] == ' '))
                best = n.size();
        }
        if (best == 0)
            continue;
        if (const FilamentDBPrinter *p = unique([&](const std::string &n) {
                return n.size() == best && boost::algorithm::starts_with(preset, n);
            }))
            return p;
    }
    return nullptr;
}

bool nozzle_types_conflict(const std::string &a, const std::string &b)
{
    const std::string fa = fold(a), fb = fold(b);
    return !fa.empty() && !fb.empty() && fa != fb;
}

std::string nozzle_type_by_name(const std::vector<FilamentDBPrinter> &printers, const std::string &nozzle_name,
                                const FilamentDBPrinter *ours)
{
    if (nozzle_name.empty())
        return {};
    if (ours != nullptr)
        for (const FilamentDBNozzle &n : ours->nozzles)
            if (n.name == nozzle_name)
                return n.type;
    std::string type;
    bool        found = false;
    for (const FilamentDBPrinter &p : printers)
        for (const FilamentDBNozzle &n : p.nozzles)
            if (n.name == nozzle_name) {
                if (found && fold(n.type) != fold(type))
                    return {};
                type  = n.type;
                found = true;
            }
    return type;
}

std::string installed_nozzle_type(const FilamentDBPrinter &printer, double nozzle_diameter, bool high_flow)
{
    const FilamentDBNozzle *found = nullptr;
    for (const FilamentDBNozzle &n : printer.nozzles)
        if (std::abs(n.diameter - nozzle_diameter) < 0.001 && n.high_flow == high_flow) {
            if (found != nullptr)
                return {};
            found = &n;
        }
    return found != nullptr ? found->type : std::string();
}

bool calibration_from_other_printer(const FilamentCalibration &cal,
                                    const std::vector<FilamentDBPrinter> &printers,
                                    const FilamentDBPrinter *our_printer,
                                    const std::string &printer_name)
{
    if (!cal.printer.empty())
        // Scoped to a printer: ours or not, whatever its nozzle.
        return fold(cal.printer) != fold(printer_name);
    if (our_printer == nullptr || cal.nozzle_name.empty())
        return false;
    // A shared row: foreign only when its nozzle is installed elsewhere and not on
    // our printer (nozzle names are meant to be unique, but needn't be).
    auto has_nozzle = [&cal](const FilamentDBPrinter &p) {
        return std::any_of(p.nozzles.begin(), p.nozzles.end(),
                           [&cal](const FilamentDBNozzle &n) { return n.name == cal.nozzle_name; });
    };
    if (has_nozzle(*our_printer))
        return false;
    return std::any_of(printers.begin(), printers.end(),
                       [&](const FilamentDBPrinter &p) { return &p != our_printer && has_nozzle(p); });
}

int pick_scanned_preset(const std::vector<ScanPresetCandidate> &presets,
                        const std::string &filament_id, const std::string &filament_name,
                        double nozzle_diameter, bool high_flow,
                        const std::function<std::string()> &installed_type)
{
    int exact = -1;
    std::vector<int> family;
    for (int i = 0; i < int(presets.size()); ++i) {
        const ScanPresetCandidate &p = presets[i];
        if (p.name == filament_name && exact < 0)
            exact = i;
        const std::string hint = boost::algorithm::trim_copy(p.nozzle_hint);
        if (hint.empty())
            continue;
        if ((!filament_id.empty() && p.filamentdb_id == filament_id) || p.name == filament_name + " " + hint)
            family.push_back(i);
    }
    if (family.empty())
        return exact;

    std::vector<int> fits;
    for (int i : family)
        if (hint_matches_nozzle(parse_nozzle_hint(presets[i].nozzle_hint), nozzle_diameter, high_flow))
            fits.push_back(i);
    auto narrow = [&fits](auto &&keep) {
        std::vector<int> kept;
        for (int i : fits)
            if (keep(i))
                kept.push_back(i);
        if (!kept.empty())
            fits = std::move(kept);
    };
    if (fits.size() > 1 && installed_type) {
        // Same diameter and flow, different nozzles ("0.4 Brass HF" vs "0.4 Tungsten
        // Carbide HF"): the nozzle actually on the printer decides.
        const std::string type = fold(installed_type());
        if (!type.empty())
            narrow([&](int i) { return fold(parse_nozzle_hint(presets[i].nozzle_hint).type) == type; });
    }
    if (fits.size() > 1)
        narrow([&](int i) { return presets[i].compatible; });
    if (!fits.empty())
        return fits.front();

    // No sibling for this nozzle.
    if (exact >= 0)
        return exact;
    for (int i : family)
        if (presets[i].compatible)
            return i;
    return family.front();
}

} // namespace filamentdb_detail

FilamentDBSyncResult sync_filament_to_filamentdb_detailed(
    const std::string &api_url,
    const std::string &preset_name,
    const DynamicPrintConfig &config,
    double nozzle_diameter,
    bool high_flow,
    bool allow_create)
{
    FilamentDBSyncResult result;

    if (api_url.empty()) {
        result.error_message = "FilamentDB URL is not configured (Preferences → filamentdb_url)";
        return result;
    }

    // Build base URL and the per-name endpoint with nozzle query params.
    std::string base = api_url;
    if (!base.empty() && base.back() == '/')
        base.pop_back();
    const std::string name_url_unqueried = base + "/api/filaments/" + Http::url_encode(preset_name);
    const std::string query = (nozzle_diameter > 0)
        ? "?nozzle_diameter=" + std::to_string(nozzle_diameter)
            + "&high_flow=" + (high_flow ? "1" : "0")
        : std::string();
    const std::string name_url = name_url_unqueried + query;

    // Build update body: {"name": "...", "config": {...}}. The registered
    // filamentdb_id rides along automatically (build_sync_body emits every key).
    const std::string update_body = build_sync_body(preset_name, config);

    BOOST_LOG_TRIVIAL(info) << "FilamentDB: Syncing preset '" << preset_name << "' (POST " << name_url << ")";

    // Attempt 1: POST /api/filaments/{name} — canonical update path.
    HttpAttempt a1 = http_post_json(name_url, update_body);
    result.method = "POST";
    result.http_status = a1.status;

    if (a1.ok()) {
        // #36 Phase 2: a 201 means the per-name POST CREATED the record — some
        // servers implement it as a create-on-missing upsert. With create suppressed
        // (allow_create=false, the manual toolbar sync), that would silently create
        // and bypass the Create/Link prompt, so route it through would_create like
        // any other create-fallback. A 200 (updated an existing record) is a normal
        // sync and reports success.
        if (!allow_create && a1.status == 201) {
            result.would_create = true;
            parse_match_fields(result, a1.body); // bind the new id if the GUI proceeds
            BOOST_LOG_TRIVIAL(info) << "FilamentDB: '" << preset_name
                                    << "' created by upsert (201); create suppressed";
            return result;
        }
        result.success = true;
        result.created_new = (a1.status == 201);
        result.existed_before = !result.created_new;
        parse_match_fields(result, a1.body); // #36: matchedBy/matchedName/filamentId for GUI re-stamp
        BOOST_LOG_TRIVIAL(info) << "FilamentDB: Synced '" << preset_name << "' (HTTP " << a1.status << ")";
        return result;
    }

    // #36 Phase 2: a 409 name_id_mismatch is a RECONCILE signal, not a transport
    // failure — the server refused to mutate because the carried filamentdb_id
    // resolves to a differently-named filament (a renamed preset vs a copied id,
    // indistinguishable server-side). Surface the structured fields so the GUI can
    // prompt the user, instead of folding the raw body into a generic error below.
    if (a1.status == 409 && extract_json_string(a1.body, "error") == "name_id_mismatch") {
        result.http_status      = 409;
        result.name_id_mismatch = true;
        result.matched_by       = "id";
        result.matched_id       = extract_json_string(a1.body, "filamentId");
        result.matched_name     = extract_json_string(a1.body, "matchedName");
        result.sent_name        = extract_json_string(a1.body, "sentName");
        result.error_message    = "name_id_mismatch";
        BOOST_LOG_TRIVIAL(info) << "FilamentDB: 409 name_id_mismatch for '" << preset_name
                                << "' — filamentdb_id resolves to '" << result.matched_name << "'";
        return result; // success stays false; the GUI branches on name_id_mismatch
    }

    // 404 from the per-name route means "filament not found" → switch to create.
    // Other failures (500, network errors) are reported as-is without retry.
    if (a1.status != 404 && a1.status != 405 && a1.status != 501) {
        if (!a1.transport_error.empty())
            result.error_message = a1.transport_error;
        else
            result.error_message = "HTTP " + std::to_string(a1.status)
                                 + (a1.body.empty() ? "" : (" — " + a1.body.substr(0, 200)));
        BOOST_LOG_TRIVIAL(warning) << result.error_message;
        return result;
    }

    // #36 Phase 2: the per-name POST hit a status the upsert treats as a
    // create-fallback — 404 (no such record) or 405/501 (no per-name route, e.g. a
    // server that only supports collection create). With create suppressed
    // (allow_create=false — the manual toolbar sync), report `would_create` on
    // EXACTLY the cases the auto path would have collection-created on, so the GUI
    // offers Create-new / Link-to-existing instead of failing outright. It's a
    // decision point, not an error — leave error_message empty. (If create is then
    // attempted and genuinely fails, that surfaces as an error from Attempt 2/3.)
    if (!allow_create) {
        result.would_create  = true;
        result.http_status   = a1.status; // 404/405/501
        result.error_message.clear();
        BOOST_LOG_TRIVIAL(info) << "FilamentDB: '" << preset_name
                                << "' has no updatable record (HTTP " << a1.status
                                << "); create suppressed (allow_create=false)";
        return result;
    }

    // Attempt 2: collection create — POST /api/filaments with {name, type, vendor, config}.
    // Server requires `type` and `vendor`; everything else is optional and stored
    // server-side (see Filament model). We extract from the preset's config.
    std::string filament_type   = filamentdb_detail::config_first_string(config, "filament_type");
    std::string filament_vendor = filamentdb_detail::config_first_string(config, "filament_vendor");
    if (filament_type.empty())   filament_type   = "PLA";
    if (filament_vendor.empty()) filament_vendor = "User";

    // A per-nozzle preset ("<base> 0.4 Brass") is one nozzle of the record "<base>":
    // create that record, not a suffixed one. The update below then finds it through
    // the server's base-name fallback and routes the calibration by the hint.
    const std::string create_name =
        filamentdb_detail::strip_nozzle_suffix(preset_name, filamentdb_detail::nozzle_hint(config));

    std::string create_body = "{"
        "\"name\":\""   + json_escape(create_name)    + "\","
        "\"type\":\""   + json_escape(filament_type)  + "\","
        "\"vendor\":\"" + json_escape(filament_vendor) + "\""
        "}";

    const std::string collection_url = base + "/api/filaments";
    BOOST_LOG_TRIVIAL(info) << "FilamentDB: '" << create_name << "' missing — creating via POST " << collection_url;

    HttpAttempt a2 = http_post_json(collection_url, create_body);
    if (!a2.ok()) {
        result.method = "POST collection";
        result.http_status = a2.status;
        if (!a2.transport_error.empty())
            result.error_message = "Create failed: " + a2.transport_error;
        else
            result.error_message = "Create failed: HTTP " + std::to_string(a2.status)
                                 + (a2.body.empty() ? "" : (" — " + a2.body.substr(0, 200)));
        BOOST_LOG_TRIVIAL(warning) << result.error_message;
        return result;
    }

    // Attempt 3: now that the entry exists, retry the per-name update so the
    // server populates calibrations / per-nozzle data. This is the "second
    // half" of the upsert: create gave us metadata, update gives us the
    // calibration body that the create endpoint silently ignored.
    BOOST_LOG_TRIVIAL(info) << "FilamentDB: shell created (HTTP " << a2.status << "); retrying update";
    HttpAttempt a3 = http_post_json(name_url, update_body);
    result.method = "POST (after create)";
    result.http_status = a3.status;
    if (!a3.ok()) {
        // Create did succeed — the calibration push didn't. Treat as soft-success
        // but surface the partial state.
        result.success = true;
        result.created_new = true;
        result.existed_before = false;
        result.error_message = "Created '" + create_name + "' but calibration update returned HTTP "
                             + std::to_string(a3.status);
        BOOST_LOG_TRIVIAL(warning) << result.error_message;
        return result;
    }

    result.success = true;
    result.created_new = true;
    result.existed_before = false;
    parse_match_fields(result, a3.body); // #36: bind the freshly-created record's id too
    BOOST_LOG_TRIVIAL(info) << "FilamentDB: Created and populated '" << preset_name
                            << "' (create=" << a2.status << ", update=" << a3.status << ")";
    return result;
}

bool sync_filament_to_filamentdb(
    const std::string &api_url,
    const std::string &preset_name,
    const DynamicPrintConfig &config,
    std::string &error_message,
    double nozzle_diameter,
    bool high_flow)
{
    auto r = sync_filament_to_filamentdb_detailed(api_url, preset_name, config,
                                                   nozzle_diameter, high_flow);
    error_message = r.error_message;
    return r.success;
}

FilamentDBSyncResult resync_filament_to_filamentdb_by_id(
    const std::string &api_url,
    const std::string &filament_id,
    const std::string &preset_name,
    const DynamicPrintConfig &config,
    double nozzle_diameter,
    bool high_flow,
    bool rename_only)
{
    FilamentDBSyncResult result;

    if (api_url.empty()) {
        result.error_message = "FilamentDB URL is not configured (Preferences → filamentdb_url)";
        return result;
    }
    if (filament_id.empty()) {
        result.error_message = "No filament id to re-sync";
        return result;
    }

    std::string base = api_url;
    if (!base.empty() && base.back() == '/')
        base.pop_back();
    // A pure rename pushes no calibration, so the nozzle query (which only routes
    // per-nozzle calibration server-side) is omitted along with the config body.
    const std::string query = (!rename_only && nozzle_diameter > 0)
        ? "?nozzle_diameter=" + std::to_string(nozzle_diameter)
            + "&high_flow=" + (high_flow ? "1" : "0")
        : std::string();
    // ObjectId addressing — the AUTHORITATIVE form. The server (#867) resolves by
    // this URL id and ignores any filamentdb_id the config body still carries, so a
    // stale/copied id can't redirect the write. No create-on-404 fallback: a 404
    // here means the record was deleted, which is a hard error, not a create.
    const std::string id_url = base + "/api/filaments/" + Http::url_encode(filament_id) + query;
    // Carry the LOCAL preset name in the body so the authoritative (id-addressed)
    // update can propagate a rename to the DB record. Without it, a locally-renamed
    // preset would keep the DB record under its old name and hit name_id_mismatch
    // again on every later sync (Codex P2). rename_only sends the name alone (no
    // calibration/structured keys) so the record's saved settings are preserved.
    const std::string body = rename_only
        ? build_rename_body(preset_name, filament_id)
        : build_sync_body(preset_name, config);

    BOOST_LOG_TRIVIAL(info) << "FilamentDB: re-syncing by id (POST " << id_url
                            << (rename_only ? ", rename-only" : "") << ")";
    HttpAttempt a = http_post_json(id_url, body);
    result.method      = "POST by-id";
    result.http_status = a.status;

    if (a.ok()) {
        result.success        = true;
        result.existed_before = true;
        result.matched_id     = filament_id;
        parse_match_fields(result, a.body);
        BOOST_LOG_TRIVIAL(info) << "FilamentDB: re-synced by id " << filament_id
                                << " (HTTP " << a.status << ")";
        return result;
    }

    if (!a.transport_error.empty())
        result.error_message = a.transport_error;
    else
        result.error_message = "HTTP " + std::to_string(a.status)
                             + (a.body.empty() ? "" : (" — " + a.body.substr(0, 200)));
    BOOST_LOG_TRIVIAL(warning) << "FilamentDB: by-id re-sync failed: " << result.error_message;
    return result;
}

bool list_filamentdb_candidates(
    const std::string &api_url,
    const std::string &vendor,
    const std::string &type,
    std::vector<FilamentDBCandidate> &out,
    std::string &error_message)
{
    out.clear();
    error_message.clear();

    if (api_url.empty()) {
        error_message = "FilamentDB URL is not configured (Preferences → filamentdb_url)";
        return false;
    }

    // Reuse the export bundle (GET /api/filaments/prusaslicer) — it emits
    // filamentdb_id per [filament:Name] section and honors server-side vendor/type
    // exact-match filters, so we get a small, parse-ready candidate set with no
    // JSON dependency (parse_filamentdb_bundle handles the INI).
    std::string url = api_url;
    if (!url.empty() && url.back() != '/')
        url += '/';
    url += "api/filaments/prusaslicer";
    std::string sep = "?";
    if (!vendor.empty()) { url += sep + "vendor=" + Http::url_encode(vendor); sep = "&"; }
    if (!type.empty())   { url += sep + "type="   + Http::url_encode(type);   sep = "&"; }

    BOOST_LOG_TRIVIAL(info) << "FilamentDB: listing link candidates (GET " << url << ")";

    std::string response_body;
    bool ok = false;
    auto http = Http::get(std::move(url));
    http.on_complete([&](std::string body, unsigned status) {
            if (status == 200) {
                response_body = std::move(body);
                ok = true;
            } else {
                error_message = "FilamentDB returned HTTP " + std::to_string(status);
            }
        })
        .on_error([&](std::string body, std::string error, unsigned status) {
            error_message = "FilamentDB connection failed: " + error;
            if (status > 0)
                error_message += " (HTTP " + std::to_string(status) + ")";
        })
        .perform_sync();

    if (!ok) {
        BOOST_LOG_TRIVIAL(warning) << "FilamentDB: candidate list failed: " << error_message;
        return false;
    }

    out = filamentdb_detail::bundle_to_candidates(response_body);
    BOOST_LOG_TRIVIAL(info) << "FilamentDB: " << out.size() << " link candidate(s)";
    return true;
}

SpoolCheckResult check_filament_spool(
    const std::string &api_url,
    const std::string &filament_name,
    double weight_g)
{
    SpoolCheckResult result;
    result.filament_name = filament_name;
    result.required_weight_g = weight_g;

    if (weight_g <= 0 || filament_name.empty() || api_url.empty())
        return result; // ok=true, has_data=false

    std::string url = api_url;
    if (!url.empty() && url.back() != '/')
        url += '/';
    url += "api/filaments/" + Http::url_encode(filament_name)
         + "/spool-check?weight=" + std::to_string(weight_g);

    BOOST_LOG_TRIVIAL(info) << "FilamentDB: Spool check for '" << filament_name
                            << "' requiring " << weight_g << "g";

    std::string response_body;
    auto http = Http::get(std::move(url));
    http.on_complete([&](std::string body, unsigned status) {
            if (status == 200) {
                response_body = std::move(body);
            } else {
                BOOST_LOG_TRIVIAL(debug) << "FilamentDB: Spool check returned HTTP " << status;
            }
        })
        .on_error([&](std::string body, std::string error, unsigned status) {
            BOOST_LOG_TRIVIAL(debug) << "FilamentDB: Spool check failed: " << error;
        })
        .perform_sync();

    if (response_body.empty())
        return result; // ok=true, has_data=false — can't reach server, don't block

    // Simple JSON parsing (no library dependency)
    // Check "ok":true/false
    auto pos_ok = response_body.find("\"ok\":");
    if (pos_ok != std::string::npos) {
        auto val_start = pos_ok + 5;
        while (val_start < response_body.size() && response_body[val_start] == ' ')
            ++val_start;
        result.ok = response_body.substr(val_start, 4) == "true";
        result.has_data = true;
    }

    // Extract "warning":"..." — scan for the closing quote while honoring
    // JSON escapes so an embedded \" (e.g. a quoted spool label inside the
    // message) doesn't truncate the text. Decode the common escapes inline
    // so the user-facing string renders cleanly.
    auto pos_warn = response_body.find("\"warning\":\"");
    if (pos_warn != std::string::npos) {
        auto parse_hex4 = [](const std::string &s, std::size_t at, std::uint32_t &out) {
            if (at + 4 > s.size()) return false;
            std::uint32_t v = 0;
            for (int k = 0; k < 4; ++k) {
                char ch = s[at + k];
                int d;
                if (ch >= '0' && ch <= '9') d = ch - '0';
                else if (ch >= 'a' && ch <= 'f') d = 10 + (ch - 'a');
                else if (ch >= 'A' && ch <= 'F') d = 10 + (ch - 'A');
                else return false;
                v = (v << 4) | static_cast<std::uint32_t>(d);
            }
            out = v;
            return true;
        };
        auto append_utf8 = [](std::string &dst, std::uint32_t cp) {
            if (cp < 0x80) {
                dst += static_cast<char>(cp);
            } else if (cp < 0x800) {
                dst += static_cast<char>(0xC0 |  (cp >> 6));
                dst += static_cast<char>(0x80 |  (cp        & 0x3F));
            } else if (cp < 0x10000) {
                dst += static_cast<char>(0xE0 |  (cp >> 12));
                dst += static_cast<char>(0x80 | ((cp >> 6)  & 0x3F));
                dst += static_cast<char>(0x80 |  (cp        & 0x3F));
            } else {
                dst += static_cast<char>(0xF0 |  (cp >> 18));
                dst += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
                dst += static_cast<char>(0x80 | ((cp >> 6)  & 0x3F));
                dst += static_cast<char>(0x80 |  (cp        & 0x3F));
            }
        };
        std::size_t i = pos_warn + 11;
        std::string decoded;
        decoded.reserve(64);
        bool terminated = false;
        while (i < response_body.size()) {
            char c = response_body[i];
            if (c == '"') { terminated = true; break; }
            if (c == '\\' && i + 1 < response_body.size()) {
                char esc = response_body[i + 1];
                switch (esc) {
                    case '"':  decoded += '"';  i += 2; continue;
                    case '\\': decoded += '\\'; i += 2; continue;
                    case '/':  decoded += '/';  i += 2; continue;
                    case 'n':  decoded += '\n'; i += 2; continue;
                    case 't':  decoded += '\t'; i += 2; continue;
                    case 'r':  decoded += '\r'; i += 2; continue;
                    case 'b':  decoded += '\b'; i += 2; continue;
                    case 'f':  decoded += '\f'; i += 2; continue;
                    case 'u': {
                        // \uXXXX — decode to UTF-8. Recognize a UTF-16
                        // surrogate pair (\uD8xx\uDCxx) so non-BMP code
                        // points (emoji, etc.) round-trip correctly. An
                        // unpaired surrogate (lone high or low) would
                        // produce invalid UTF-8, so substitute U+FFFD.
                        std::uint32_t cp = 0;
                        if (!parse_hex4(response_body, i + 2, cp)) {
                            // Malformed — preserve the literal escape so
                            // information isn't silently lost.
                            decoded += c;
                            ++i;
                            continue;
                        }
                        std::size_t consumed = 6;
                        if (cp >= 0xD800 && cp <= 0xDBFF
                            && i + 12 <= response_body.size()
                            && response_body[i + 6] == '\\'
                            && response_body[i + 7] == 'u') {
                            std::uint32_t low = 0;
                            if (parse_hex4(response_body, i + 8, low)
                                && low >= 0xDC00 && low <= 0xDFFF) {
                                cp = 0x10000
                                    + ((cp - 0xD800) << 10)
                                    +  (low - 0xDC00);
                                consumed = 12;
                            }
                        }
                        if (cp >= 0xD800 && cp <= 0xDFFF)
                            cp = 0xFFFD;
                        append_utf8(decoded, cp);
                        i += consumed;
                        continue;
                    }
                    default:
                        // Unknown / non-JSON escape — preserve verbatim
                        // (both the backslash and the following char) so
                        // we don't silently corrupt the message.
                        decoded += c;
                        ++i;
                        continue;
                }
            }
            decoded += c;
            ++i;
        }
        if (terminated)
            result.warning = std::move(decoded);
    }

    // If no spools array or "message" about no data, treat as no data
    if (response_body.find("\"spools\":[]") != std::string::npos)
        result.has_data = false;

    BOOST_LOG_TRIVIAL(info) << "FilamentDB: Spool check result: ok=" << result.ok
                            << " has_data=" << result.has_data
                            << (result.warning.empty() ? "" : " warning=" + result.warning);
    return result;
}

} // namespace Slic3r
