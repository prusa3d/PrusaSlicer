#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "slic3r/Utils/PrinterTools.hpp"

using namespace Slic3r;
using namespace Slic3r::printer_tools_detail;

namespace {

// GET /api/v1/tools from Prusa-Firmware-Buddy v6.9.2-hy.3 (tools_renderer.cpp): docks 1, 2, 3
// and 5 calibrated, 3 empty, 5 loaded without vendor or color.
const std::string FIRMWARE_BODY =
    R"({"tools":{"1":{"loaded":true,"material":"PLA","vendor":"Prusament","color":"Orange","color_hex":"#F8651B","nozzle_diameter":0.40,"hardened":false,"high_flow":false},)"
    R"("2":{"loaded":true,"material":"PETG","vendor":"Polymaker","color":"Black","color_hex":"#000000","nozzle_diameter":0.40,"hardened":false,"high_flow":false},)"
    R"("3":{"loaded":false,"material":"","vendor":"","color":"","color_hex":"","nozzle_diameter":0.40,"hardened":false,"high_flow":false},)"
    R"("5":{"loaded":true,"material":"PA","vendor":"","color":"","color_hex":"","nozzle_diameter":0.60,"hardened":true,"high_flow":true}}})";

PrinterTools parse_ok(const std::string &body)
{
    PrinterTools out;
    std::string  error;
    REQUIRE(parse_tools_json(body, out, error));
    return out;
}

std::string tool_body(const std::string &key, const std::string &fields)
{
    return R"({"tools":{")" + key + R"(":{)" + fields + "}}}";
}

const std::string LOADED = R"("loaded":true,"material":"PETG","nozzle_diameter":0.4)";

} // namespace

TEST_CASE("The firmware's tools body parses with gaps kept", "[PrinterTools]")
{
    const PrinterTools t = parse_ok(FIRMWARE_BODY);
    REQUIRE(t.tools.size() == 4);
    CHECK(t.warnings.empty());

    CHECK(t.tools[0].extruder_idx == 0);
    CHECK(t.tools[0].loaded);
    CHECK(t.tools[0].material == "PLA");
    CHECK(t.tools[0].vendor == "Prusament");
    CHECK(t.tools[0].color == "Orange");
    CHECK(t.tools[0].color_hex == "#F8651B");
    CHECK(t.tools[0].nozzle_diameter == Catch::Approx(0.4));
    CHECK_FALSE(t.tools[0].hardened);
    CHECK_FALSE(t.tools[0].high_flow);

    CHECK(t.tools[2].extruder_idx == 2);
    CHECK_FALSE(t.tools[2].loaded);

    // Dock 4 isn't calibrated: tool 5 is still extruder index 4
    CHECK(t.tools[3].extruder_idx == 4);
    CHECK(t.tools[3].material == "PA");
    CHECK(t.tools[3].vendor.empty());
    CHECK(t.tools[3].color_hex.empty());
    CHECK(t.tools[3].nozzle_diameter == Catch::Approx(0.6));
    CHECK(t.tools[3].hardened);
    CHECK(t.tools[3].high_flow);
}

TEST_CASE("No calibrated dock is an empty list, not an error", "[PrinterTools]")
{
    const PrinterTools t = parse_ok(R"({"tools":{}})");
    CHECK(t.tools.empty());
    CHECK(t.warnings.empty());
}

TEST_CASE("Tools come out in tool order, not key order", "[PrinterTools]")
{
    const PrinterTools t = parse_ok(R"({"tools":{"10":{)" + LOADED + R"(},"2":{)" + LOADED + "}}}");
    REQUIRE(t.tools.size() == 2);
    CHECK(t.tools[0].extruder_idx == 1);
    CHECK(t.tools[1].extruder_idx == 9);
}

TEST_CASE("Unknown keys are ignored", "[PrinterTools]")
{
    const PrinterTools t = parse_ok(R"({"version":2,"tools":{"1":{)" + LOADED + R"(,"spool_id":"x"}}})");
    REQUIRE(t.tools.size() == 1);
    CHECK(t.warnings.empty());
}

TEST_CASE("Keys that aren't tool numbers are skipped with a warning", "[PrinterTools]")
{
    for (const std::string key : {"0", "x", "01", "-1", "+1", "1234", "99999999999", "1.5", ""}) {
        CAPTURE(key);
        const PrinterTools t = parse_ok(tool_body(key, LOADED));
        CHECK(t.tools.empty());
        CHECK(t.warnings.size() == 1);
    }
    // Beyond the INDX's 8 tools is still a tool number; the printer profile decides
    CHECK(parse_ok(tool_body("9", LOADED)).tools.size() == 1);
}

TEST_CASE("Tool entries with wrong types are skipped, the rest kept", "[PrinterTools]")
{
    const std::vector<std::string> bad = {
        R"("loaded":"true","material":"PLA","nozzle_diameter":0.4)",
        R"("material":"PLA","nozzle_diameter":0.4)",
        R"("loaded":true,"material":"PLA","nozzle_diameter":"0.40")",
        R"("loaded":true,"material":"PLA")",
        R"("loaded":true,"material":"PLA","nozzle_diameter":0.4,"vendor":null)",
        R"("loaded":true,"material":"PLA","nozzle_diameter":0.4,"color":7)",
        R"("loaded":true,"material":"PLA","nozzle_diameter":0.4,"color_hex":{})",
        R"("loaded":true,"material":"PLA","nozzle_diameter":0.4,"hardened":"no")",
        R"("loaded":true,"material":"PLA","nozzle_diameter":0.4,"high_flow":1)",
        R"("loaded":true,"material":"","nozzle_diameter":0.4)",
        R"("loaded":true,"nozzle_diameter":0.4)",
    };
    for (const std::string &fields : bad) {
        CAPTURE(fields);
        const PrinterTools t = parse_ok(R"({"tools":{"1":{)" + fields + R"(},"2":{)" + LOADED + "}}}");
        REQUIRE(t.tools.size() == 1);
        CHECK(t.tools[0].extruder_idx == 1);
        CHECK(t.warnings.size() == 1);
    }
    // A tool value that isn't an object
    const PrinterTools t = parse_ok(R"({"tools":{"1":[1,2],"2":{)" + LOADED + "}}}");
    CHECK(t.tools.size() == 1);
    CHECK(t.warnings.size() == 1);
}

TEST_CASE("An unloaded tool needs no material and reports no names", "[PrinterTools]")
{
    const PrinterTools t = parse_ok(tool_body("1", R"("loaded":false,"material":"PLA","vendor":"X","nozzle_diameter":0.4)"));
    REQUIRE(t.tools.size() == 1);
    CHECK_FALSE(t.tools[0].loaded);
    CHECK(t.tools[0].material.empty());
    CHECK(t.tools[0].vendor.empty());
}

TEST_CASE("Colors are normalized to uppercase, bad ones dropped with a warning", "[PrinterTools]")
{
    const auto hex_of = [](const std::string &hex, size_t warnings) {
        const PrinterTools t = parse_ok(tool_body("1", LOADED + R"(,"color":"C","color_hex":")" + hex + R"(")"));
        REQUIRE(t.tools.size() == 1);
        CHECK(t.warnings.size() == warnings);
        return t.tools[0].color_hex;
    };
    CHECK(hex_of("#f8651b", 0) == "#F8651B");
    CHECK(hex_of("#FFA500", 0) == "#FFA500");
    CHECK(hex_of("", 0).empty());
    CHECK(hex_of("#GGGGGG", 1).empty());
    CHECK(hex_of("F8651B", 1).empty());
    CHECK(hex_of("#FFF", 1).empty());
    CHECK(hex_of("#F8651B0", 1).empty());

    CHECK(normalize_color_hex("#00ff7F") == "#00FF7F");
    CHECK(normalize_color_hex(" #00FF7F").empty());
}

TEST_CASE("Bodies that aren't the tools object fail with a reason", "[PrinterTools]")
{
    for (const std::string body : {"", "oops", "<html><body>Login</body></html>", "[1,2]", R"({"tools":[1,2]})",
                                   R"({"tools":"none"})", R"({"tool":{}})", R"({"tools":{"1":{"loaded":tr)", "null"}) {
        CAPTURE(body);
        PrinterTools out;
        out.warnings.push_back("stale");
        std::string  error;
        CHECK_FALSE(parse_tools_json(body, out, error));
        CHECK_FALSE(error.empty());
        CHECK(out.tools.empty());
    }
}

TEST_CASE("Status pages are summarized in one line", "[PrinterTools]")
{
    CHECK(status_page_summary(R"({"title": "404: Not Found","message":""})", 404) == "404: Not Found");
    CHECK(status_page_summary(R"({"title": "500: Internal Server Error","message":"boom"})", 500) == "500: Internal Server Error: boom");
    CHECK(status_page_summary("401: Unauthorized\n\n\n", 401) == "401: Unauthorized");
    CHECK(status_page_summary("\n  503: Service Unavailable  \nretry\n", 503) == "503: Service Unavailable");
    // The firmware cuts pages at 127 bytes, which can leave the JSON unterminated
    CHECK(status_page_summary(R"({"title": "500: Internal Server Error","message":"a very long message that got cu)", 500) ==
          "500: Internal Server Error");
    CHECK(status_page_summary("", 502) == "HTTP 502");
    CHECK(status_page_summary(std::string(300, 'x'), 500).size() == 120);
}

TEST_CASE("Status page summaries stay valid UTF-8 and bounded", "[PrinterTools]")
{
    // A two-byte character straddling the cut
    const std::string accented = std::string(116, 'a') + "\xC3\xAD" + std::string(20, 'b');
    const std::string cut      = status_page_summary(accented, 500);
    CHECK(cut.size() <= 120);
    CHECK(cut.substr(cut.size() - 3) == "...");
    CHECK(cut.find('\xC3') == std::string::npos);

    // Latin-1 is no use to a message box
    CHECK(status_page_summary("Chyba serveru: p\xF8\xEDli\xB9 mnoho", 500) == "HTTP 500");

    // A huge body with an unterminated title: only its start is looked at
    const std::string huge = R"({"title": ")" + std::string(1 << 20, 'x');
    CHECK(status_page_summary(huge, 500).size() <= 120);
}

TEST_CASE("Tools that are listed but unreadable are recorded as such", "[PrinterTools]")
{
    const PrinterTools t = parse_ok(R"({"tools":{"x":{},"3":{"loaded":"yes"},"1":{)" + LOADED + R"(},"2":[1]}})");
    REQUIRE(t.tools.size() == 1);
    CHECK(t.warnings.size() == 3);
    // "x" isn't a tool number, so it isn't among them
    CHECK(t.unreadable == std::vector<int>{1, 2});
}

// --- Moonraker: GET /printer/objects/query?filaments=slots,loaded&indx_nozzles=nozzles -----

namespace {

// The Core One INDX port of Klipper: T0 a spool of Filament DB, T1 one of Dockside's own list
// (vendor and color name), T2 empty, T3 a material alone. Invented filaments.
const std::string MOONRAKER_BODY =
    R"({"result":{"eventtime":1.0,"status":{"filaments":{"loaded":["PLA","PETG","---","ASA"],"slots":[)"
    R"({"material":"PLA","vendor":"Examplevendor","name":"Examplevendor PLA Ocean Blue","color":"#1f5fa8","filament_id":"65a1f0","spool_id":"65a1f1"},)"
    R"({"material":"PETG","vendor":"Othervendor","name":"Signal Yellow","color":"#f5c400","filament_id":null,"spool_id":null},)"
    R"({"material":"---","vendor":null,"name":null,"color":null,"filament_id":null,"spool_id":null},)"
    R"({"material":"ASA","vendor":null,"name":null,"color":null,"filament_id":null,"spool_id":null}]},)"
    R"("indx_nozzles":{"nozzles":[{"diameter":0.4,"high_flow":true,"hardened":false},)"
    R"({"diameter":0.6,"high_flow":false,"hardened":true},{"diameter":0.4},null]}}}})";

PrinterTools moonraker_ok(const std::string &body, bool expect_named = true)
{
    PrinterTools out;
    std::string  error;
    bool         named = false;
    REQUIRE(parse_moonraker_json(body, out, named, error));
    CHECK(named == expect_named);
    return out;
}

} // namespace

TEST_CASE("Klipper's tools, as Moonraker reports them", "[PrinterTools]")
{
    const PrinterTools t = moonraker_ok(MOONRAKER_BODY);
    REQUIRE(t.tools.size() == 4);
    CHECK(t.warnings.empty());
    CHECK(t.unreadable.empty());

    const PrinterTool &db = t.tools[0];
    CHECK(db.extruder_idx == 0);
    CHECK(db.loaded);
    CHECK(db.material == "PLA");
    CHECK(db.vendor == "Examplevendor");
    CHECK(db.name == "Examplevendor PLA Ocean Blue");
    CHECK(db.color == "Ocean Blue");
    CHECK(db.product == "PLA Ocean Blue");
    CHECK(db.color_hex == "#1F5FA8");
    CHECK(db.filament_id == "65a1f0");
    CHECK(db.nozzle_diameter == Catch::Approx(0.4));
    CHECK(db.high_flow);
    CHECK_FALSE(db.hardened);

    const PrinterTool &own = t.tools[1];
    CHECK(own.vendor == "Othervendor");
    CHECK(own.color == "Signal Yellow");
    CHECK(own.filament_id.empty());
    CHECK(own.hardened);
    CHECK(own.nozzle_diameter == Catch::Approx(0.6));

    CHECK_FALSE(t.tools[2].loaded);
    CHECK(t.tools[2].material.empty());

    const PrinterTool &bare = t.tools[3];
    CHECK(bare.loaded);
    CHECK(bare.material == "ASA");
    CHECK(bare.vendor.empty());
    CHECK(bare.color_hex.empty());
    CHECK(bare.nozzle_diameter == Catch::Approx(0.));
}

TEST_CASE("A Klipper without slots reports the materials alone", "[PrinterTools]")
{
    const PrinterTools t = moonraker_ok(
        R"({"result":{"status":{"filaments":{"loaded":["PLA","---",5]},"indx_nozzles":{"nozzles":"x"}}}})", false);
    REQUIRE(t.tools.size() == 2);
    CHECK(t.tools[0].material == "PLA");
    CHECK_FALSE(t.tools[1].loaded);
    CHECK(t.unreadable == std::vector<int>{2});
    CHECK(t.warnings.size() == 1);
}

TEST_CASE("Moonraker replies that aren't Klipper's tools", "[PrinterTools]")
{
    for (const std::string &body :
         {std::string("<html>"), std::string("{}"), std::string(R"({"result":{"status":{}}})"),
          std::string(R"({"result":{"status":{"filaments":3}}})"), std::string(R"({"result":{"status":{"filaments":{"slots":"x"}}}})")}) {
        PrinterTools out;
        std::string  error;
        bool         named = true;
        CHECK_FALSE(parse_moonraker_json(body, out, named, error));
        CHECK_FALSE(error.empty());
    }
}

TEST_CASE("Moonraker slots that can't be read are skipped", "[PrinterTools]")
{
    const PrinterTools t = moonraker_ok(R"({"result":{"status":{"filaments":{"slots":[)"
                                        R"("x",{"material":"PLA","vendor":5},)"
                                        R"({"material":"PLA","color":"red","filament_id":"bad id!"}]}}}})");
    REQUIRE(t.tools.size() == 1);
    CHECK(t.tools[0].extruder_idx == 2);
    CHECK(t.tools[0].color_hex.empty());
    CHECK(t.tools[0].filament_id.empty());
    CHECK(t.unreadable == std::vector<int>{0, 1});
    CHECK(t.warnings.size() == 3);
}

TEST_CASE("The color of a spool's name", "[PrinterTools]")
{
    CHECK(klipper_colour_name("Prusament PLA Galaxy Black", "Prusament", "PLA") == "Galaxy Black");
    CHECK(klipper_colour_name("prusament  pla galaxy black", "Prusament", "PLA") == "galaxy black");
    CHECK(klipper_colour_name("Galaxy Black", "Prusament", "PLA") == "Galaxy Black");
    CHECK(klipper_colour_name("3D-Fuel Pro PCTG White", "3D Fuel", "PCTG") == "Pro PCTG White");
    CHECK(klipper_colour_name("PLA Red", "", "PLA") == "Red");
    CHECK(klipper_colour_name("", "Spike", "PLA").empty());
    CHECK(klipper_product("Prusament PLA Galaxy Black", "Prusament") == "PLA Galaxy Black");
    CHECK(klipper_product("Galaxy Black", "") == "Galaxy Black");
}
