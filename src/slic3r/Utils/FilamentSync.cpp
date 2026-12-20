///|/ Copyright (c) 2026
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/
#include "FilamentSync.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <tuple>

#include <boost/algorithm/string/predicate.hpp>
#include <boost/filesystem.hpp>
#include <boost/format.hpp>
#include <boost/log/trivial.hpp>

#include "libslic3r/AppConfig.hpp"
#include "libslic3r/Preset.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/PrintConfig.hpp"

namespace Slic3r {
namespace filament_sync {

namespace {

std::string lower(const std::string &s)
{
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return out;
}

// Lowercased alphanumeric words; "grey" is spelled "gray" like the printer's color.
std::vector<std::string> tokens(const std::string &s)
{
    std::vector<std::string> out;
    std::string              word;
    for (unsigned char c : s + ' ') {
        if (std::isalnum(c)) {
            word += char(std::tolower(c));
        } else if (!word.empty()) {
            out.emplace_back(word == "grey" ? "gray" : word);
            word.clear();
        }
    }
    return out;
}

bool contains_sequence(const std::vector<std::string> &haystack, const std::vector<std::string> &needle)
{
    return !needle.empty() && std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end()) != haystack.end();
}

// The printer's preset color names (Prusa-Firmware-Buddy filament_library.cpp).
bool is_colour_word(const std::string &w)
{
    static const std::set<std::string> words = {"red",    "orange", "green", "brown",   "blue",    "gray",
                                                "cyan",   "purple", "magenta", "pink",  "yellow",  "silver",
                                                "black",  "natural", "white", "gold"};
    return words.count(w) > 0;
}

// The printer's unnamed user colors COLOR1..COLOR8 say nothing about the filament.
std::vector<std::string> colour_words(const std::string &color)
{
    const std::string l = lower(color);
    if (l.size() == 6 && l.compare(0, 5, "color") == 0 && l[5] >= '1' && l[5] <= '8')
        return {};
    return tokens(color);
}

// The name a candidate is shown with, without a printer scope after "@".
std::string display_name(const Candidate &c)
{
    std::string s = c.alias.empty() ? c.name : c.alias;
    if (const size_t at = s.find('@'); at != std::string::npos)
        s = s.substr(0, at);
    return s;
}

int rgb_distance(const std::string &a, const std::string &b)
{
    const std::string na = printer_tools_detail::normalize_color_hex(a);
    const std::string nb = printer_tools_detail::normalize_color_hex(b);
    if (na.empty() || nb.empty())
        return std::numeric_limits<int>::max();
    int d = 0;
    for (int i = 1; i < 7; i += 2) {
        const int x = std::stoi(na.substr(i, 2), nullptr, 16) - std::stoi(nb.substr(i, 2), nullptr, 16);
        d += x * x;
    }
    return d;
}

// How far apart two "#RRGGBB" colors look: the CIE76 difference of their CIELAB values (sRGB, D65),
// or -1 when either isn't such a color. Around 2 is just noticeable.
double colour_difference(const std::string &a, const std::string &b)
{
    const auto lab = [](const std::string &hex) {
        double rgb[3];
        for (int i = 0; i < 3; ++i) {
            const double c = std::stoi(hex.substr(1 + 2 * i, 2), nullptr, 16) / 255.;
            rgb[i]         = c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
        }
        const auto f = [](double t) { return t > 216. / 24389. ? std::cbrt(t) : (24389. / 27. * t + 16.) / 116.; };
        const double x = f((0.4124 * rgb[0] + 0.3576 * rgb[1] + 0.1805 * rgb[2]) / 0.95047);
        const double y = f(0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2]);
        const double z = f((0.0193 * rgb[0] + 0.1192 * rgb[1] + 0.9505 * rgb[2]) / 1.08883);
        return std::array<double, 3>{116. * y - 16., 500. * (x - y), 200. * (y - z)};
    };
    const std::string na = printer_tools_detail::normalize_color_hex(a);
    const std::string nb = printer_tools_detail::normalize_color_hex(b);
    if (na.empty() || nb.empty())
        return -1.;
    const std::array<double, 3> la = lab(na), lb = lab(nb);
    return std::sqrt(std::pow(la[0] - lb[0], 2) + std::pow(la[1] - lb[1], 2) + std::pow(la[2] - lb[2], 2));
}

// Colors this far apart are different filaments: white and teal are 44 apart, while white and
// off-white (11), or black and dark gray (21), are shades the printer's color names lump
// together
constexpr double OTHER_COLOUR = 25.;

bool is_fiber_filled(const std::string &name)
{
    const std::vector<std::string> t = tokens(name);
    for (size_t i = 0; i < t.size(); ++i) {
        const std::string &w = t[i];
        if ((w.size() >= 2 && (w.compare(0, 2, "cf") == 0 || w.compare(0, 2, "gf") == 0) &&
             std::all_of(w.begin() + 2, w.end(), [](char c) { return std::isdigit((unsigned char) c); })))
            return true;
        if ((w == "carbon" || w == "glass") && i + 1 < t.size() && (t[i + 1] == "fiber" || t[i + 1] == "fibre"))
            return true;
    }
    return false;
}

// Words as a product name has them: "PLA+" is "PLA Plus"
std::vector<std::string> product_tokens(std::string s)
{
    for (size_t at = s.find('+'); at != std::string::npos; at = s.find('+', at))
        s.replace(at, 1, " plus ");
    return tokens(s);
}

bool has_word(const std::string &s, const char *word)
{
    const std::vector<std::string> words = tokens(s);
    return std::find(words.begin(), words.end(), word) != words.end();
}

bool is_number(const std::string &w)
{
    return std::all_of(w.begin(), w.end(), [](char c) { return std::isdigit((unsigned char) c); });
}

// What the tool asks for, prepared once.
struct Wanted
{
    const PrinterTool       &tool;
    bool                     vendor_known;
    std::string              vendor_key;
    std::vector<std::string> colour;     // color words, may be empty
    std::set<std::string>    product;     // words of the product name beyond vendor and material
    std::string              product_end; // the last of them, usually the color's
    bool                     fiber_filled; // the product name says carbon or glass fiber, or carbon alone
    std::set<std::string>    plain_words; // vendor, material, color and product words of the tool
    std::string              material_key; // the material's letters and digits, lowercase

    explicit Wanted(const PrinterTool &t)
        : tool(t)
        , vendor_known(!is_placeholder_vendor(t.vendor))
        , vendor_key(filament_sync::vendor_key(t.vendor))
        , colour(colour_words(t.color))
        , fiber_filled(is_fiber_filled(t.product) || has_word(t.product, "carbon"))
    {
        for (const auto &w : tokens(t.vendor)) plain_words.insert(w);
        for (const auto &w : tokens(t.material)) {
            plain_words.insert(w);
            material_key += w;
        }
        for (const auto &w : product_tokens(t.product))
            if (!plain_words.count(w)) {
                product.insert(w);
                product_end = w;
            }
        for (const auto &w : colour) plain_words.insert(w);
        plain_words.insert(product.begin(), product.end());
    }
};

// Whether a name is "<vendor> <material> <more words>", the vendor and material spelled any way
// the candidates match ("BambuLab" for "Bambu Lab", "TPE" for "TPU")
bool names_more_than_filament(const Wanted &want, const std::vector<std::string> &words)
{
    std::string vendor;
    for (size_t i = 0; i + 2 < words.size(); ++i) {
        vendor += words[i];
        if (filament_sync::vendor_key(vendor) != want.vendor_key)
            continue;
        std::string material;
        for (size_t j = i + 1; j + 1 < words.size(); ++j) {
            material += words[j];
            // The printer keeps 7 characters of a type's name, as in same_material()
            const bool cut = want.tool.material.size() == 7 && material.size() > want.material_key.size() &&
                             material.compare(0, want.material_key.size(), want.material_key) == 0;
            if (same_material(want.material_key, material) || cut)
                return true;
        }
    }
    return false;
}

// Whether a user preset whose name has these words, inheriting the system preset shown as parent,
// is a copy saved from a variant under its name ("Prusament PLA Blend Tuned" from "Prusament PLA
// Blend"), so that the words after the material name the variant, not a color
bool copies_variant(const Wanted &want, const std::vector<std::string> &words, const std::string &parent)
{
    const std::vector<std::string> p = tokens(parent);
    return names_more_than_filament(want, p) && words.size() >= p.size() && std::equal(p.begin(), p.end(), words.begin());
}

// The "#RRGGBB" in a name, as in the presets made for the printer's unnamed user colors
std::string hex_in_name(const std::string &name)
{
    for (size_t at = name.find('#'); at != std::string::npos; at = name.find('#', at + 1))
        if (at + 7 == name.size() || (at + 7 < name.size() && !std::isalnum((unsigned char) name[at + 7])))
            if (std::string hex = printer_tools_detail::normalize_color_hex(name.substr(at, 7)); !hex.empty())
                return hex;
    return {};
}

// The words of a preset's name that describe its filament: without a printer scope after "@", and
// without a nozzle part from its diameter on ("Pro PCTG Translucent Yellow 0.4 Other HF")
std::vector<std::string> filament_words(const Candidate &c)
{
    std::vector<std::string> words = product_tokens(display_name(c));
    for (size_t i = 0; i + 1 < words.size(); ++i)
        if (words[i] == "0" && std::isdigit((unsigned char) words[i + 1].front())) {
            words.resize(i);
            break;
        }
    return words;
}

// Words of the tool's product name that a preset lacks in its name, vendor and type: "Pro PCTG
// Daffodil Yellow" lacks "Translucent" of "Pro PCTG, Translucent Yellow".
int missing_product_words(const Wanted &want, const Candidate &c)
{
    const std::vector<std::string> words = filament_words(c);
    std::set<std::string>          has(words.begin(), words.end());
    for (const std::string *s : {&c.vendor, &c.type})
        for (const auto &w : product_tokens(*s)) has.insert(w);
    return int(std::count_if(want.product.begin(), want.product.end(), [&](const std::string &w) { return !has.count(w); }));
}

// The tool's vendor, material, color and product words, and the preset's vendor in any spelling
std::set<std::string> known_words(const Wanted &want, const Candidate &c)
{
    std::set<std::string> known = want.plain_words;
    for (const auto &w : tokens(c.vendor)) known.insert(w);
    if (vendor_key(c.vendor) == "prusament")
        for (const char *w : {"prusament", "prusa", "polymers"}) known.insert(w);
    return known;
}

// The words of another product than the tool's in a preset's name, 0 without a product name:
// "Daffodil" for "Pro PCTG, Translucent Yellow", "High Speed" for "PLA Gravity Grey", "PolyTerra"
// for "Panchroma Satin PLA Teal". Words after its color, or after the name of the system preset
// it was saved from, name the user's copy ("Tuned") rather than a product.
int foreign_words(const Wanted &want, const Candidate &c)
{
    if (want.product.empty())
        return 0;
    std::vector<std::string> words = filament_words(c);
    const auto colour = std::find_if(words.rbegin(), words.rend(), [&](const std::string &w) {
        return w == want.product_end || std::find(want.colour.begin(), want.colour.end(), w) != want.colour.end();
    });
    const std::vector<std::string> parent = product_tokens(c.parent);
    if (colour != words.rend())
        words.erase(std::prev(colour.base()), words.end());
    else if (!c.is_system && !parent.empty() && words.size() >= parent.size() && std::equal(parent.begin(), parent.end(), words.begin()))
        words.resize(parent.size());
    const std::set<std::string> known = known_words(want, c);
    // A number is a version or a share of a fill ("PLA+ 2.0", "Magnetite 40%") rather than a product
    return int(std::count_if(words.begin(), words.end(), [&](const std::string &w) { return !known.count(w) && !is_number(w); }));
}

// How far a preset is from the tool's product name, 0 without one: the product's words it lacks,
// and the words of another product it has
int product_mismatch(const Wanted &want, const Candidate &c)
{
    return want.product.empty() ? 0 : missing_product_words(want, c) + foreign_words(want, c);
}

// Whether a preset's name or type says carbon or glass fiber, as an abrasive one's name does with
// "Carbon" alone ("Extrudr GreenTEC Pro Carbon")
bool names_fiber(const Candidate &c)
{
    const std::string name = display_name(c);
    return is_fiber_filled(name) || is_fiber_filled(c.type) || (c.is_abrasive && (has_word(name, "carbon") || has_word(name, "glass")));
}

// 0: the tool's color, by hex or by name. 1: nothing says another color. 2: another color.
int colour_tier(const Wanted &want, const Candidate &c)
{
    // A tool without a color says nothing against any preset
    if (want.colour.empty() && want.tool.color_hex.empty())
        return 1;
    const std::string              name  = display_name(c);
    const std::vector<std::string> words = tokens(name);
    // A hex in the name is the color, whatever the preset's own color was edited to since
    if (const std::string named = hex_in_name(name); !named.empty() && !want.tool.color_hex.empty())
        return named == printer_tools_detail::normalize_color_hex(want.tool.color_hex) ? 0 : 2;
    if ((!want.tool.color_hex.empty() && rgb_distance(c.colour, want.tool.color_hex) == 0) || contains_sequence(words, want.colour))
        return 0;
    // A color the product name has too ("Black Silver Glitter") isn't another
    for (const std::string &w : words)
        if (is_colour_word(w) && std::find(want.colour.begin(), want.colour.end(), w) == want.colour.end() && !want.product.count(w))
            return 2;
    // A user preset named "<vendor> <material> <color>", as new presets are: what follows the
    // material is a color even when the printer's list doesn't have it (a user color named
    // "Clear"), and the preset's own color differs. In a system preset it names a variant
    // ("Prusament PETG Carbon Fiber"), which the printer can't tell apart, and so it does in a
    // copy saved from the variant under its name ("Prusament PLA Blend Tuned"), and in a preset
    // with every word of the tool's product name ("Gizmo Dorks HIPS MultiMaterial"). make_plan()
    // starts a new preset from a template that doesn't make it look like such a copy.
    if (!c.is_system && want.vendor_known && !want.tool.color_hex.empty() &&
        !printer_tools_detail::normalize_color_hex(c.colour).empty() && names_more_than_filament(want, words) &&
        !copies_variant(want, words, c.parent) && (want.product.empty() || missing_product_words(want, c) > 0))
        return 2;
    // A user preset's color is its filament's, as in Filament DB's presets, whatever the name says
    // ("PolyLite PLA Teal"): one clearly unlike the tool's is another color. One still its system
    // parent's was never picked, like a system preset's.
    if (!c.is_system && want.vendor_known &&
        printer_tools_detail::normalize_color_hex(c.colour) != printer_tools_detail::normalize_color_hex(c.parent_colour) &&
        colour_difference(c.colour, want.tool.color_hex) > OTHER_COLOUR)
        return 2;
    return 1;
}

// Words of the name beyond vendor, material, color and product: for a white Overture PLA,
// "Overture PLA White" says less than "Overture PLA Matte White", so it is the closer match.
int extra_words(const Wanted &want, const Candidate &c)
{
    std::set<std::string> plain = known_words(want, c);
    for (const auto &w : tokens(c.type)) plain.insert(w);
    int n = 0;
    for (const std::string &w : tokens(display_name(c)))
        if (!plain.count(w))
            ++n;
    return n;
}

int vendor_preference(const Candidate &c)
{
    const std::string k = vendor_key(c.vendor);
    if (k == "generic")
        return 0;
    if (k == "prusament")
        return 1;
    return c.is_system ? 2 : 3;
}

// Lower is better. The first entries are what the tool tells apart: abrasive and color, then the
// fiber fill and product that a material assigned in Prusa Connect names. The rest only orders
// presets that fit equally well.
using Rank = std::tuple<int, int, int, int, int, int, int, std::string>;

Rank rank(const Wanted &want, const Candidate &c)
{
    const int abrasive = (!want.tool.hardened && c.is_abrasive) ? 1 : 0;
    const int tier     = colour_tier(want, c);
    // A fiber-filled product ("XPETG CF") isn't its line's unfilled filament, nor the other way round
    const int fiber    = (!want.product.empty() && want.fiber_filled != names_fiber(c)) ? 1 : 0;
    const int product  = product_mismatch(want, c);
    if (want.vendor_known)
        return {abrasive, tier, fiber, product, extra_words(want, c), rgb_distance(c.colour, want.tool.color_hex), c.is_system ? 1 : 0, c.name};
    return {abrasive, tier, fiber, product, vendor_preference(c), extra_words(want, c), rgb_distance(c.colour, want.tool.color_hex), c.name};
}

bool fits_better(const Rank &a, const Rank &b)
{
    return std::make_pair(std::get<0>(a), std::get<1>(a)) < std::make_pair(std::get<0>(b), std::get<1>(b));
}

// Whether a fits better than b, of as good a color, by what only Prusa Connect's product name
// tells: the fiber fill, then the product, when a is closer and names no other. Between presets
// that each name another product ("Toolbox Red" and "Fire Engine Red" for "Iron Red"), fewer
// words is no better fit. Without a brand, words a product shares with a preset ("Matte") don't
// say it's that vendor's.
bool names_product_better(const Wanted &want, const Candidate &a, const Candidate &b)
{
    if (!want.vendor_known)
        return false;
    const Rank ra = rank(want, a), rb = rank(want, b);
    if (std::get<0>(ra) != std::get<0>(rb) || std::get<1>(ra) > std::get<1>(rb))
        return false;
    if (std::get<2>(ra) != std::get<2>(rb))
        return std::get<2>(ra) < std::get<2>(rb);
    return std::get<3>(ra) < std::get<3>(rb) && foreign_words(want, a) == 0;
}

// A selected preset that fits as well as the best one is the user's choice to keep. The printer
// reports vendor, material and color, not a variant such as matte, silk or carbon fiber, and a
// product name from Prusa Connect doesn't say which of the product's presets suits the nozzle.
bool fits_as_well(const Wanted &want, const Candidate &selected, const Candidate &best)
{
    const Rank rs = rank(want, selected), rb = rank(want, best);
    return std::make_pair(std::get<0>(rs), std::get<1>(rs)) == std::make_pair(std::get<0>(rb), std::get<1>(rb)) &&
           !names_product_better(want, best, selected);
}

const Candidate *best_of(const Wanted &want, const std::vector<const Candidate *> &set)
{
    const Candidate *best = nullptr;
    Rank             best_rank;
    for (const Candidate *c : set) {
        Rank r = rank(want, *c);
        if (!best || r < best_rank) {
            best      = c;
            best_rank = std::move(r);
        }
    }
    return best;
}

std::string mm(double d) { return (boost::format("%.2f") % d).str(); }

// What a row says about the tool whatever preset the extruder gets: an unnamed vendor, a nozzle
// unlike the profile's
std::vector<std::string> tool_notes(const PrinterTool &tool, const ExtruderState &ex, bool vendor_known, const std::string &source)
{
    std::vector<std::string> notes;
    const int                n = tool.extruder_idx + 1;
    if (!vendor_known)
        notes.emplace_back(tool.vendor.empty() ?
            (boost::format("%1% reports no vendor for tool %2%.") % source % n).str() :
            (boost::format("Vendor \"%1%\" on tool %2% is one of the printer's unnamed user vendors.") % tool.vendor % n).str());
    if (std::abs(tool.nozzle_diameter - ex.nozzle_diameter) > 0.005)
        notes.emplace_back((boost::format("Tool %1% has a %2% mm nozzle; the printer profile has %3% mm.") % n %
                            mm(tool.nozzle_diameter) % mm(ex.nozzle_diameter)).str());
    if (tool.high_flow != ex.high_flow)
        notes.emplace_back((boost::format("Tool %1% has a %2% nozzle; the printer profile has a %3% one.") % n %
                            (tool.high_flow ? "high flow" : "standard flow") % (ex.high_flow ? "high flow" : "standard flow")).str());
    return notes;
}

std::string abrasive_note(const PrinterTool &tool, const Candidate &c)
{
    return (boost::format("%1% is abrasive, and tool %2%'s nozzle isn't hardened.") % display_name(c) % (tool.extruder_idx + 1)).str();
}


// Lowercased names of the .ini files in a preset folder; the filesystem may tell case apart, the
// preset names don't.
std::set<std::string> ini_stems(const PresetCollection &presets)
{
    namespace fs = boost::filesystem;
    std::set<std::string>     out;
    const fs::path            dir = fs::path(presets.path_from_name("probe")).parent_path();
    boost::system::error_code ec;
    if (!dir.empty() && fs::is_directory(dir, ec))
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
            if (boost::iequals(it->path().extension().string(), ".ini"))
                out.insert(lower(it->path().stem().string()));
    return out;
}

// PrusaSlicer's filament_colour default, "#RRGGBB": a new preset's color when the tool has none.
std::string default_filament_colour()
{
    const ConfigOptionDef *def = print_config_def.get("filament_colour");
    return def && def->default_value ? printer_tools_detail::normalize_color_hex(def->default_value->serialize()) : std::string();
}

// A new preset's color: the tool's, else PrusaSlicer's default rather than its template's
std::string new_preset_colour(const PrinterTool &tool) { return tool.color_hex.empty() ? default_filament_colour() : tool.color_hex; }

// Keyed by vendor and material: several tools with the same filament share one new preset.
struct PendingCreate
{
    std::string name;
    std::string template_preset;
};

} // namespace

std::string vendor_key(const std::string &vendor)
{
    std::string k;
    for (unsigned char c : vendor)
        if (std::isalnum(c))
            k += char(std::tolower(c));
    return k == "prusapolymers" ? "prusament" : k;
}

bool is_placeholder_vendor(const std::string &vendor)
{
    const std::string k = vendor_key(vendor);
    return k.empty() || (k.size() == 7 && k.compare(0, 6, "vendor") == 0 && k[6] >= '1' && k[6] <= '8');
}

bool same_material(const std::string &tool_material, const std::string &preset_type)
{
    const std::string a = lower(tool_material), b = lower(preset_type);
    if (a.empty() || b.empty())
        return false;
    if (a == b)
        return true;
    static const std::set<std::string> flexible = {"flex", "tpu", "tpe", "peba"};
    if (flexible.count(a) && flexible.count(b))
        return true;
    // The printer keeps 7 characters of a type's name (filament.hpp, filament_name_buffer_size).
    return a.size() == 7 && b.size() > 7 && b.compare(0, 7, a) == 0;
}

std::string check_new_preset_name(const std::string &name)
{
    if (name.empty())
        return "the name is empty";
    // Names sorting before "- default -" break the filament lists' binary search.
    if (!std::isalnum((unsigned char) name.front()))
        return "a preset name has to start with a letter or digit";
    if (std::isspace((unsigned char) name.back()))
        return "a preset name can't end with a space";
    for (const char c : std::string("<>[]:/\\|?*\""))
        if (name.find(c) != std::string::npos)
            return std::string("a preset name can't contain ") + c;
    if (boost::algorithm::ends_with(name, Preset::suffix_modified()))
        return "a preset name can't end with \"" + Preset::suffix_modified() + "\"";
    if (name.size() > 200)
        return "the name is too long";
    return {};
}

Plan make_plan(const PrinterTools &tools, const std::vector<ExtruderState> &extruders,
               const std::set<std::string> &taken_names, const std::string &name_tag)
{
    Plan plan;
    // Who reported the tools, in the notes: the printer, or Prusa Connect
    const std::string source = tools.source.empty() ? std::string("The printer") : tools.source;
    for (const std::string &w : tools.warnings)
        plan.notes.emplace_back(source + " sent " + w + ".");

    std::set<std::string>                  taken = taken_names;
    // By vendor_key + '\n' + lowercased material: one per template, as compatibility is per extruder
    std::map<std::string, std::vector<PendingCreate>> creates;

    // A new preset of the tool's vendor, material and color, or another tool's new preset of them
    // when its template suits this extruder too; without one, failure says why
    const auto new_preset = [&](const PrinterTool &tool, const ExtruderState &ex, const Wanted &want,
                                std::string &failure) -> std::optional<PendingCreate> {
        // The presets carry the colors, so tools with different colors don't share one: by hex,
        // else by color name
        std::string colour_key = tool.color_hex;
        if (colour_key.empty())
            for (const std::string &w : want.colour)
                colour_key += ' ' + w;
        const std::string key = want.vendor_key + '\n' + lower(tool.material) + '\n' + colour_key;
        // A template this tool can use: compatible with its extruder, of its material, and not
        // abrasive on a nozzle that isn't hardened
        const auto usable_template = [&](const std::string &name) {
            return std::any_of(ex.candidates.begin(), ex.candidates.end(), [&](const Candidate &c) {
                return c.name == name && c.is_compatible && same_material(tool.material, c.type) &&
                       (tool.hardened || !c.is_abrasive) && (c.is_visible || c.is_system);
            });
        };
        std::vector<PendingCreate> &pending = creates[key];
        const auto shared = std::find_if(pending.begin(), pending.end(),
                                         [&](const PendingCreate &p) { return usable_template(p.template_preset); });
        if (shared != pending.end())
            return *shared;

        // Named like a per-color preset: "Polymaker PETG Black"; an unnamed user color by its hex
        const std::string colour = !want.colour.empty() ? tool.color : tool.color_hex;
        const std::string base   = tool.vendor + " " + tool.material + (colour.empty() ? "" : " " + colour);
        std::string       name   = base;
        if (taken.count(lower(name)))
            name += " @" + name_tag;
        for (int i = 2; taken.count(lower(name)); ++i)
            name = base + " @" + name_tag + " " + std::to_string(i);

        // Start from a preset of the same material: the extruder's own, else Generic,
        // Prusament, another vendor's, a user preset; installed ones first. The new preset
        // inherits a system template, or what a user template inherits. Last come templates
        // that would leave it inheriting a variant whose name its own continues: made from a
        // copy of "Spectrum PETG Matt" for a user color "Matt Olive", "Spectrum PETG Matt
        // Olive" would pass for a copy of the variant and never count as another color.
        std::vector<const Candidate *> templates;
        bool                            abrasive_only = false;
        for (const Candidate &c : ex.candidates) {
            if (!c.is_compatible || !same_material(tool.material, c.type) || !(c.is_visible || c.is_system))
                continue;
            if (!tool.hardened && c.is_abrasive) {
                abrasive_only = true;
                continue;
            }
            templates.push_back(&c);
        }
        // The words of the new preset's name as colour_tier() reads them, without the "@"
        const std::vector<std::string> new_words = tokens(name.substr(0, name.find('@')));
        const auto                     template_rank = [&](const Candidate *c) {
            const bool variant = copies_variant(want, new_words, c->is_system ? display_name(*c) : c->parent);
            return std::make_tuple(variant ? 1 : 0, c->is_visible ? 0 : 1, c->name == ex.selected ? 0 : 1,
                                   vendor_preference(*c), c->name);
        };
        const Candidate *tmpl = templates.empty() ? nullptr :
            *std::min_element(templates.begin(), templates.end(),
                              [&](const Candidate *a, const Candidate *b) { return template_rank(a) < template_rank(b); });

        if (!tmpl) {
            failure = abrasive_only ?
                (boost::format("The only %1% presets are abrasive, and tool %2%'s nozzle isn't hardened.") % tool.material %
                 (tool.extruder_idx + 1)).str() :
                (boost::format("There is no %1% preset for this printer to start a %2% preset from.") % tool.material % tool.vendor).str();
            return std::nullopt;
        }
        if (const std::string bad = check_new_preset_name(name); !bad.empty()) {
            failure = "Can't name a preset \"" + name + "\": " + bad + ".";
            return std::nullopt;
        }
        taken.insert(lower(name));
        pending.push_back(PendingCreate{name, tmpl->name});
        return pending.back();
    };

    for (const PrinterTool &tool : tools.tools) {
        if (tool.extruder_idx < 0 || size_t(tool.extruder_idx) >= extruders.size()) {
            plan.notes.emplace_back((boost::format("Tool %1% isn't in the printer profile, which has %2% extruders.") %
                                     (tool.extruder_idx + 1) % extruders.size()).str());
            continue;
        }
        const ExtruderState &ex = extruders[tool.extruder_idx];
        ExtruderPlan         row;
        row.idx  = tool.extruder_idx;
        row.tool = tool;
        if (!tool.loaded) {
            plan.extruders.emplace_back(std::move(row));
            continue;
        }

        const Wanted want(tool);
        row.notes = tool_notes(tool, ex, want.vendor_known, source);

        // Usable for this tool: compatible with the extruder and of the same material
        std::vector<const Candidate *> visible, invisible_system;
        for (const Candidate &c : ex.candidates) {
            if (!c.is_compatible || !same_material(tool.material, c.type))
                continue;
            if (want.vendor_known && vendor_key(c.vendor) != want.vendor_key)
                continue;
            if (c.is_visible)
                visible.push_back(&c);
            else if (c.is_system)
                invisible_system.push_back(&c);
        }

        // The preset of the tool's very filament, when Klipper names one of Filament DB's: the
        // spool was picked from there, and Filament DB made this preset for it (its filamentdb_id).
        // It goes first, whatever its vendor, material and color say; the selected one of several.
        const Candidate *same_filament = nullptr;
        if (!tool.filament_id.empty()) {
            std::vector<const Candidate *> same;
            for (const Candidate &c : ex.candidates)
                if (c.is_compatible && c.is_visible && c.filamentdb_id == tool.filament_id)
                    same.push_back(&c);
            const auto current = std::find_if(same.begin(), same.end(), [&](const Candidate *c) { return c->name == ex.selected; });
            same_filament = current != same.end() ? *current : best_of(want, same);
            if (!same_filament)
                row.notes.emplace_back("No preset of Filament DB's " + (tool.name.empty() ? std::string("filament") : tool.name) +
                                       " is installed for this extruder.");
        }

        const Candidate *pick = same_filament ? same_filament : best_of(want, visible);
        if (pick && !same_filament) {
            const auto current = std::find_if(visible.begin(), visible.end(), [&](const Candidate *c) { return c->name == ex.selected; });
            if (current != visible.end() && fits_as_well(want, **current, *pick))
                pick = *current;
        }
        // A system preset that isn't installed, when nothing installed fits, only another color
        // does, or it fits Prusa Connect's product better
        bool install = false;
        if (const Candidate *hidden = same_filament ? nullptr : best_of(want, invisible_system);
            hidden && (!pick || (colour_tier(want, *pick) == 2 && fits_better(rank(want, *hidden), rank(want, *pick))) ||
                       names_product_better(want, *hidden, *pick))) {
            pick    = hidden;
            install = true;
        }

        // A known vendor's filament whose presets are all another color gets one of its own
        std::optional<PendingCreate> create;
        std::string                  failure;
        if (!same_filament && want.vendor_known && (!pick || colour_tier(want, *pick) == 2))
            create = new_preset(tool, ex, want, failure);

        if (create) {
            row.action          = Action::Create;
            row.preset          = create->name;
            row.template_preset = create->template_preset;
            row.vendor          = tool.vendor;
            pick                = nullptr;
        } else if (pick) {
            row.action = install ? Action::Install : pick->name == ex.selected ? Action::Keep : Action::Select;
            row.preset = pick->name;
            // Only another color fits, and a preset of the tool's own couldn't be made
            if (!failure.empty())
                row.notes.emplace_back(failure);
        } else {
            row.action = Action::NoMatch;
            row.notes.emplace_back(want.vendor_known ? failure :
                                                       (boost::format("No %1% preset fits this printer.") % tool.material).str());
        }

        if (pick) {
            if (!tool.hardened && pick->is_abrasive)
                row.notes.emplace_back(abrasive_note(tool, *pick));
            // (the tool's very filament is its color, whatever the preset's default color says)
            if (!same_filament && colour_tier(want, *pick) == 2)
                row.notes.emplace_back((boost::format("No %1% preset is %2%; %3% is the closest.") % tool.material %
                                        (want.colour.empty() ? tool.color_hex : tool.color) % pick->name).str());
        }
        if (row.action == Action::Create)
            row.preset_colour = new_preset_colour(tool);
        else if (pick)
            row.preset_colour = printer_tools_detail::normalize_color_hex(pick->colour);
        plan.extruders.emplace_back(std::move(row));
    }

    // What the preview offers instead, once every tool has its plan, so offers don't change the
    // names of the presets the plan creates
    for (ExtruderPlan &row : plan.extruders) {
        if (row.action == Action::NotLoaded)
            continue;
        const PrinterTool   &tool = row.tool;
        const ExtruderState &ex   = extruders[row.idx];
        const Wanted         want(tool);
        std::vector<Alternative> &alts = row.alternatives;
        const std::vector<std::string> notes = tool_notes(tool, ex, want.vendor_known, source);

        // A preset of the tool's own color, from a template that isn't abrasive on this nozzle;
        // failure says why there's none
        std::string failure;
        if (want.vendor_known && row.action != Action::Create)
            if (const std::optional<PendingCreate> made = new_preset(tool, ex, want, failure))
                alts.push_back({Action::Create, made->name, made->template_preset, tool.vendor, new_preset_colour(tool), notes});

        // An existing preset comes with the tool's notes and warnings of its own, as the plan's pick
        // does: abrasive filament, and another color than the tool's
        const auto notes_for = [&](const Candidate &c) {
            std::vector<std::string> out          = notes;
            const bool               other_colour = colour_tier(want, c) == 2;
            if (other_colour && !failure.empty())
                out.push_back(failure);
            if (!tool.hardened && c.is_abrasive)
                out.emplace_back(abrasive_note(tool, c));
            if (other_colour)
                out.emplace_back((boost::format("Tool %1% has %2% filament; %3% is another color.") % (tool.extruder_idx + 1) %
                                  (want.colour.empty() ? tool.color_hex : tool.color) % c.name).str());
            return out;
        };

        // The extruder's presets of the material, each group best first: the tool's vendor's, the
        // vendor's system presets that aren't installed, then other vendors'
        std::vector<const Candidate *> own, hidden, others;
        for (const Candidate &c : ex.candidates) {
            if (!c.is_compatible || !same_material(tool.material, c.type) || c.name == row.preset)
                continue;
            const bool vendors = !want.vendor_known || vendor_key(c.vendor) == want.vendor_key;
            if (c.is_visible)
                (vendors ? own : others).push_back(&c);
            else if (c.is_system && want.vendor_known && vendors)
                hidden.push_back(&c);
        }
        for (std::vector<const Candidate *> *group : {&own, &hidden, &others}) {
            std::sort(group->begin(), group->end(), [&](const Candidate *a, const Candidate *b) { return rank(want, *a) < rank(want, *b); });
            for (const Candidate *c : *group)
                alts.push_back({!c->is_visible ? Action::Install : c->name == ex.selected ? Action::Keep : Action::Select, c->name, {}, {},
                                printer_tools_detail::normalize_color_hex(c->colour), notes_for(*c)});
        }

        // Leaving the extruder's preset, when the plan changes it and that preset isn't offered yet
        // (another material, say)
        const bool changes = row.action == Action::Select || row.action == Action::Install || row.action == Action::Create;
        if (changes && std::none_of(alts.begin(), alts.end(), [](const Alternative &a) { return a.action == Action::Keep; })) {
            Alternative keep{Action::Keep, ex.selected};
            keep.notes          = notes;
            const auto selected = std::find_if(ex.candidates.begin(), ex.candidates.end(),
                                               [&](const Candidate &c) { return c.name == ex.selected; });
            if (selected != ex.candidates.end()) {
                keep.preset_colour = printer_tools_detail::normalize_color_hex(selected->colour);
                keep.notes         = notes_for(*selected);
            }
            alts.push_back(std::move(keep));
        }
    }
    return plan;
}

ExtruderPlan with_alternative(const ExtruderPlan &row, size_t i)
{
    ExtruderPlan out = row;
    if (i < row.alternatives.size()) {
        const Alternative &a = row.alternatives[i];
        out.action           = a.action;
        out.preset           = a.preset;
        out.template_preset  = a.template_preset;
        out.vendor           = a.vendor;
        out.preset_colour    = a.preset_colour;
        out.notes            = a.notes;
    }
    return out;
}

std::vector<ExtruderState> collect_extruder_states(const PresetBundle &bundle)
{
    // The extruder count and the per-extruder filament lists follow the edited printer preset
    const DynamicPrintConfig &printer   = bundle.printers.get_edited_preset().config;
    const auto               *diameters = printer.option<ConfigOptionFloats>("nozzle_diameter");
    const auto               *high_flow = printer.option<ConfigOptionBools>("nozzle_high_flow");

    std::vector<ExtruderState> out;
    for (size_t i = 0; i < bundle.extruders_filaments.size(); ++i) {
        const ExtruderFilaments &ef = bundle.extruders_filaments[i];
        ExtruderState            ex;
        ex.idx             = int(i);
        ex.selected        = ef.get_selected_preset_name();
        ex.nozzle_diameter = diameters && !diameters->values.empty() ? diameters->get_at(i) : 0.;
        ex.high_flow       = high_flow && !high_flow->values.empty() ? high_flow->get_at(i) : false;
        for (const Filament &f : ef) {
            const Preset *p = f.preset;
            if (!p || p->is_default || p->is_external || (p->vendor && p->vendor->templates_profile))
                continue;
            Candidate c;
            c.name          = p->name;
            c.alias         = p->alias;
            if (!p->is_system)
                if (const Preset *parent = bundle.filaments.get_preset_parent(*p); parent && parent->is_system) {
                    Candidate pc;
                    pc.name  = parent->name;
                    pc.alias = parent->alias;
                    c.parent = display_name(pc);
                    if (parent->config.has("filament_colour"))
                        c.parent_colour = parent->config.opt_string("filament_colour", 0u);
                }
            c.vendor        = p->config.has("filament_vendor") ? p->config.opt_string("filament_vendor") : std::string();
            c.type          = p->config.has("filament_type") ? p->config.opt_string("filament_type", 0u) : std::string();
            c.colour        = p->config.has("filament_colour") ? p->config.opt_string("filament_colour", 0u) : std::string();
            c.is_system     = p->is_system;
            c.is_visible    = p->is_visible;
            c.is_compatible = f.is_compatible;
            c.is_abrasive   = (p->config.has("filament_abrasive") && p->config.opt_bool("filament_abrasive", 0u)) ||
                              is_fiber_filled(p->name);
            if (const auto *id = p->config.option<ConfigOptionString>("filamentdb_id"))
                c.filamentdb_id = id->value;
            ex.candidates.emplace_back(std::move(c));
        }
        out.emplace_back(std::move(ex));
    }
    return out;
}

std::set<std::string> taken_filament_names(PresetCollection &filaments)
{
    std::set<std::string> out;
    for (const Preset &p : filaments()) {
        out.insert(lower(p.name));
        if (!p.alias.empty())
            out.insert(lower(p.alias));
    }
    for (const auto &[alias, name] : filaments.map_alias_to_profile_name())
        if (!alias.empty())
            out.insert(lower(alias));
    // Files load_presets() skipped or couldn't read still own their name on disk
    for (const std::string &stem : ini_stems(filaments))
        out.insert(stem);
    return out;
}

std::string printer_name_tag(const PresetBundle &bundle)
{
    const DynamicPrintConfig &printer = bundle.printers.get_edited_preset().config;
    const std::string model = printer.has("printer_model") ? printer.opt_string("printer_model") : std::string();
    if (model.find("INDX") != std::string::npos)
        return "INDX";
    return model.empty() ? std::string("printer") : model;
}

ApplyResult apply_presets(PresetBundle &bundle, AppConfig *app_config, const Plan &plan, const std::vector<bool> &accepted)
{
    ApplyResult r;
    if (accepted.size() != plan.extruders.size()) {
        r.errors.emplace_back("The selection doesn't match the plan.");
        return r;
    }
    PresetCollection &fil = bundle.filaments;
    namespace fs          = boost::filesystem;

    // Inserting a preset reselects the collection's selected one with force, which drops unsaved
    // edits of the edited preset: keep them and put them back
    const bool         had_edits = fil.current_is_dirty();
    DynamicPrintConfig edits;
    if (had_edits)
        edits = fil.get_edited_preset().config;

    const auto is_accepted = [&](size_t i, Action a) { return accepted[i] && plan.extruders[i].action == a; };

    std::set<std::string> failed;   // names whose create or install failed: don't select them
    std::set<std::string> done;
    bool                  inserted = false;
    bundle.cache_extruder_filaments_names();

    for (size_t i = 0; i < plan.extruders.size(); ++i) {
        if (!is_accepted(i, Action::Create))
            continue;
        const ExtruderPlan &row = plan.extruders[i];
        if (done.count(row.preset) || failed.count(row.preset))
            continue;
        const auto fail = [&](const std::string &why) {
            r.errors.emplace_back("Couldn't create \"" + row.preset + "\": " + why + ".");
            failed.insert(row.preset);
        };
        if (const std::string bad = check_new_preset_name(row.preset); !bad.empty()) {
            fail(bad);
            continue;
        }
        const bool name_taken = std::any_of(fil().begin(), fil().end(), [&](const Preset &p) {
            return boost::iequals(p.name, row.preset) || (!p.alias.empty() && boost::iequals(p.alias, row.preset));
        });
        if (name_taken || ini_stems(fil).count(lower(row.preset))) {
            fail("a preset or file of that name exists");
            continue;
        }
        // Looked up right before the insert: inserting moves presets around in the collection
        const Preset *tmpl = fil.find_preset(row.template_preset, /* first_visible_if_not_found */ false,
                                             /* respect_active_preset */ false);
        if (!tmpl) {
            fail("its template \"" + row.template_preset + "\" is gone");
            continue;
        }
        Preset &p = fil.get_preset_with_name(row.preset, tmpl);
        inserted  = true;
        if (p.is_default || p.is_system || p.is_external || p.name != row.preset) {
            fail("the name belongs to another preset");
            continue;
        }
        p.config.opt_string("filament_vendor", true) = row.vendor;
        // The tool's color (tools sharing a new preset share it); without one, not the template's
        // unrelated color but PrusaSlicer's default
        p.config.option<ConfigOptionStrings>("filament_colour", true)->values = {
            row.tool.color_hex.empty() ? default_filament_colour() : row.tool.color_hex};
        p.save();
        if (!saved_config_matches(p.file, p.config)) {
            const std::string file = p.file;
            // Not on disk, so gone at the next start: take it out of the list now. This reselects
            // with force; the edits are put back below.
            fil.delete_preset(row.preset);
            fail("couldn't write " + file);
            continue;
        }
        BOOST_LOG_TRIVIAL(info) << "Filament sync: created " << p.name << " from " << row.template_preset;
        done.insert(row.preset);
        r.created.push_back(row.preset);
    }

    for (size_t i = 0; i < plan.extruders.size(); ++i) {
        if (!is_accepted(i, Action::Install))
            continue;
        const ExtruderPlan &row = plan.extruders[i];
        if (done.count(row.preset) || failed.count(row.preset))
            continue;
        Preset *sp = fil.find_preset(row.preset, false, false);
        if (!sp || !sp->is_system) {
            r.errors.emplace_back("Couldn't install \"" + row.preset + "\": it isn't a system preset.");
            failed.insert(row.preset);
            continue;
        }
        if (app_config)
            app_config->set(AppConfig::SECTION_FILAMENTS, row.preset, "1");
        sp->is_visible = true;
        inserted       = true;
        done.insert(row.preset);
        r.installed.push_back(row.preset);
    }

    if (inserted) {
        bundle.reset_extruder_filaments();
        bundle.update_filaments_compatible(PresetSelectCompatibleType::Never);
    }
    if (had_edits && fil.get_edited_preset().config != edits) {
        fil.get_edited_preset().config = std::move(edits);
        fil.update_dirty();
    }

    for (size_t i = 0; i < plan.extruders.size(); ++i) {
        const ExtruderPlan &row = plan.extruders[i];
        if (!accepted[i] || (row.action != Action::Select && row.action != Action::Install && row.action != Action::Create) ||
            failed.count(row.preset))
            continue;
        if (row.idx < 0 || size_t(row.idx) >= bundle.extruders_filaments.size()) {
            r.errors.emplace_back((boost::format("Extruder %1% isn't in the printer profile.") % (row.idx + 1)).str());
            continue;
        }
        ExtruderFilaments &ef = bundle.extruders_filaments[row.idx];
        if (ef.get_selected_preset_name() == row.preset)
            continue;
        // Falls back to the first visible preset when the name can't be selected: check
        ef.select_filament(row.preset);
        if (ef.get_selected_preset_name() != row.preset)
            r.errors.emplace_back((boost::format("Couldn't select \"%1%\" for extruder %2%.") % row.preset % (row.idx + 1)).str());
        else
            r.selected.push_back(row.idx);
    }
    return r;
}

UnavailableExtruders unavailable_extruders(const PrinterTools &tools, size_t extruder_count)
{
    UnavailableExtruders out;
    std::vector<bool>    reported(extruder_count, false);
    for (const PrinterTool &t : tools.tools) {
        if (t.extruder_idx < 0 || size_t(t.extruder_idx) >= extruder_count)
            continue;
        reported[t.extruder_idx] = true;
        if (!t.loaded)
            out.empty.push_back(t.extruder_idx);
    }
    // Listed but unreadable: the dock is there, its state unknown
    for (const int idx : tools.unreadable)
        if (idx >= 0 && size_t(idx) < extruder_count)
            reported[idx] = true;
    for (size_t i = 0; i < extruder_count; ++i)
        if (!reported[i])
            out.uncalibrated.push_back(int(i));
    return out;
}

std::string unavailable_extruders_warning(const UnavailableExtruders &unavailable, const std::vector<unsigned int> &used,
                                          const std::vector<std::string> &filament_names, const std::string &printer_name,
                                          const std::string &sync_time)
{
    std::vector<std::string> items;
    for (const unsigned int e : used) {
        const auto  has   = [e](const std::vector<int> &v) { return std::find(v.begin(), v.end(), int(e)) != v.end(); };
        const char *state = has(unavailable.empty) ? "not loaded" : has(unavailable.uncalibrated) ? "dock not calibrated" : nullptr;
        if (state == nullptr)
            continue;
        // Not the pickers' "2 Overture PETG Black": in a sentence, that reads as a count
        const std::string name = e < filament_names.size() ? filament_names[e] : std::string();
        items.push_back("extruder " + std::to_string(e + 1) + " (" + (name.empty() ? "" : name + ", ") + state + ")");
    }
    if (items.empty())
        return {};
    std::string list = items.front();
    for (size_t i = 1; i < items.size(); ++i)
        list += (i + 1 == items.size() ? " or " : ", ") + items[i];
    return printer_name + " can't print with " + list + ", which this print uses (last sync at " + sync_time +
           "). Load the filament, or move those parts to another extruder.";
}

bool saved_config_matches(const std::string &file, const DynamicPrintConfig &config)
{
    boost::system::error_code ec;
    if (!boost::filesystem::exists(file, ec))
        return false;
    try {
        DynamicPrintConfig saved;
        saved.load(file, ForwardCompatibilitySubstitutionRule::Disable);
        for (const std::string &key : config.keys())
            if (!saved.has(key) || saved.opt_serialize(key) != config.opt_serialize(key))
                return false;
        return true;
    } catch (const std::exception &) {
        return false;
    }
}

} // namespace filament_sync
} // namespace Slic3r
