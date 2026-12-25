#include "Slic3r/Biz/Algorithms/Color.hpp"
#include "Slic3r/Biz/FileLoadingLogic.hpp"
#include "Slic3r/Biz/Format/3mf.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include "Slic3r/Biz/FileOpen/ArchiveTestUtils.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string>
#include <vector>

using namespace Slic3r;
using Slic3r::Biz::FileOpen::Tests::write_zip;
using Slic3r::Biz::FileOpen::Tests::ZipEntries;
using Slic3r::Domain::ModelVolume;

namespace {

constexpr size_t TRIANGLE_COUNT = 4;
/// Attributes of the triangles of a tetrahedron.
using TriangleAttributes = std::array<std::string, TRIANGLE_COUNT>;

std::string
make_object(int id, const TriangleAttributes& triangles, const std::string& object_attributes = {})
{
    return "<object id=\"" + std::to_string(id) + "\" type=\"model\" " + object_attributes + "><mesh>"
        "<vertices><vertex x=\"0\" y=\"0\" z=\"0\"/><vertex x=\"10\" y=\"0\" z=\"0\"/>"
        "<vertex x=\"0\" y=\"10\" z=\"0\"/><vertex x=\"0\" y=\"0\" z=\"10\"/></vertices><triangles>"
        "<triangle v1=\"0\" v2=\"2\" v3=\"1\" " + triangles[0] + "/>"
        "<triangle v1=\"0\" v2=\"1\" v3=\"3\" " + triangles[1] + "/>"
        "<triangle v1=\"0\" v2=\"3\" v3=\"2\" " + triangles[2] + "/>"
        "<triangle v1=\"1\" v2=\"2\" v3=\"3\" " + triangles[3] + "/>"
        "</triangles></mesh></object>";
}

/// The model builds the objects 1 to @p object_count.
std::string make_model(const std::string& resources, int object_count = 1)
{
    std::string items;
    for (int id = 1; id <= object_count; ++id) {
        items += "<item objectid=\"" + std::to_string(id) + "\"/>";
    }
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?><model unit=\"millimeter\""
           " xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\""
           " xmlns:m=\"http://schemas.microsoft.com/3dmanufacturing/material/2015/02\">"
           "<resources>"
        + resources
        + "</resources><build>"
        + items
        + "</build></model>";
}

const std::string BASE_MATERIALS =
    "<basematerials id=\"9\"><base name=\"A\" displaycolor=\"#FF0000\"/>"
    "<base name=\"B\" displaycolor=\"#0000FFFF\"/><base name=\"C\" displaycolor=\"#00FF00\"/>"
    "</basematerials>";

const std::string FOUR_FILAMENTS =
    R"({"filament_colour": ["#FF0000", "#00FF00", "#0000FF", "#FFFF00"]})";

struct ForeignColorsFixture
{
    ::Tests::TestTempDir temp;

    Loaded3MF load(const std::string& model, const ZipEntries& other_files = {})
    {
        ZipEntries entries{{"3D/3dmodel.model", model}};
        entries.insert(entries.end(), other_files.begin(), other_files.end());
        return load_3mf(write_zip(temp.path() / "model.3mf", entries).string());
    }

    Loaded3MF load_sliced(
        const std::string& model,
        const std::string& project_settings,
        const std::string& model_settings = {}
    )
    {
        return load(
            model,
            {{"Metadata/project_settings.config", project_settings},
             {"Metadata/model_settings.config", model_settings}}
        );
    }
};

/// Extruder of the volume, 0 without an own one.
int extruder(const ModelVolume& volume)
{
    const auto item = volume.volume_settings.overrides.get("extruder");
    return item.has_value() ? item->get<int>() : 0;
}

std::vector<std::string> paintings(const ModelVolume& volume)
{
    std::vector<std::string> result;
    for (size_t i = 0; i < TRIANGLE_COUNT; ++i) {
        result.push_back(volume.mm_segmentation_facets.get_triangle_as_string(static_cast<int>(i)));
    }
    return result;
}

std::vector<std::string> colors(const Loaded3MF& loaded)
{
    std::vector<std::string> result;
    for (const Loaded3MF::FileColor& file_color : loaded.file_colors) {
        result.push_back(
            Biz::Algorithms::Color::encode_color(file_color.color)
            + (file_color.used ? "" : " unused")
        );
    }
    return result;
}

using Strings = std::vector<std::string>;

} // namespace

TEST_CASE_METHOD(
    ForeignColorsFixture,
    "Base materials of triangles are painted",
    "[3mf][foreign_colors]"
)
{
    // The object is red, one triangle is blue.
    const Loaded3MF loaded = load(make_model(
        BASE_MATERIALS
        + make_object(1, {"", "pid=\"9\" p1=\"1\"", "", ""}, "pid=\"9\" pindex=\"0\"")
    ));

    CHECK(colors(loaded) == Strings{"#FF0000", "#0000FF", "#00FF00 unused"});
    REQUIRE(loaded.model.objects.size() == 1);
    const ModelVolume& volume = *loaded.model.objects.front()->volumes.front();
    CHECK(extruder(volume) == 1);
    CHECK(paintings(volume) == Strings{"", "8", "", ""});
}

TEST_CASE_METHOD(
    ForeignColorsFixture,
    "Color group of the materials extension",
    "[3mf][foreign_colors]"
)
{
    const Loaded3MF loaded = load(make_model(
        "<m:colorgroup id=\"5\"><m:color color=\"#123456\"/><m:color color=\"#FFFFFF\"/></m:colorgroup>"
        + make_object(
            1,
            {"pid=\"5\" p1=\"1\" p2=\"0\" p3=\"0\"",
             "pid=\"5\" p1=\"1\"",
             "pid=\"5\" p1=\"0\"",
             "pid=\"5\" p1=\"1\""}
        )
    ));

    CHECK(colors(loaded) == Strings{"#123456", "#FFFFFF"});
    const ModelVolume& volume = *loaded.model.objects.front()->volumes.front();
    CHECK(extruder(volume) == 2);
    CHECK(paintings(volume) == Strings{"", "", "4", ""});
}

TEST_CASE_METHOD(
    ForeignColorsFixture,
    "Material of an object needs no painting",
    "[3mf][foreign_colors]"
)
{
    const Loaded3MF loaded = load(make_model(
        BASE_MATERIALS
            + make_object(1, {}, "pid=\"9\" pindex=\"2\"")
            + make_object(2, {}, "pid=\"9\" pindex=\"0\""),
        2
    ));

    REQUIRE(loaded.model.objects.size() == 2);
    const ModelVolume& first  = *loaded.model.objects[0]->volumes.front();
    const ModelVolume& second = *loaded.model.objects[1]->volumes.front();
    CHECK(extruder(first) == 3);
    CHECK(extruder(second) == 1);
    CHECK_FALSE(first.is_mm_painted());
    CHECK_FALSE(second.is_mm_painted());
}

TEST_CASE_METHOD(
    ForeignColorsFixture,
    "Invalid references to materials are ignored",
    "[3mf][foreign_colors]"
)
{
    const Loaded3MF loaded = load(make_model(
        BASE_MATERIALS
        + make_object(1, {"pid=\"9\" p1=\"7\"", "pid=\"4\" p1=\"0\"", "p1=\"0\"", ""})
    ));

    CHECK(loaded.file_colors.empty());
    CHECK(extruder(*loaded.model.objects.front()->volumes.front()) == 0);
}

TEST_CASE_METHOD(
    ForeignColorsFixture,
    "File with a single color has no colors",
    "[3mf][foreign_colors]"
)
{
    const Loaded3MF materials = load(make_model(
        "<basematerials id=\"9\"><base name=\"A\" displaycolor=\"#FF0000\"/></basematerials>"
        + make_object(1, {}, "pid=\"9\" pindex=\"0\"")
    ));
    const Loaded3MF filaments =
        load_sliced(make_model(make_object(1, {})), R"({"filament_colour": ["#FF0000"]})");

    for (const Loaded3MF* loaded : {&materials, &filaments}) {
        CHECK(loaded->file_colors.empty());
        CHECK(extruder(*loaded->model.objects.front()->volumes.front()) == 0);
    }
}

TEST_CASE_METHOD(
    ForeignColorsFixture,
    "Filaments and painting of BambuStudio",
    "[3mf][foreign_colors]"
)
{
    // The digits of the last painting are lower-case, the triangle is split.
    const Loaded3MF loaded = load_sliced(
        make_model(
            make_object(1, {"paint_color=\"4\"", "paint_color=\"0C\"", "", "paint_color=\"0c482\""})
                + make_object(2, {}),
            2
        ),
        FOUR_FILAMENTS,
        "<config><object id=\"1\"><metadata key=\"name\" value=\"Tetra\"/>"
        "<metadata key=\"extruder\" value=\"4\"/></object></config>"
    );

    CHECK(colors(loaded) == Strings{"#FF0000", "#00FF00", "#0000FF", "#FFFF00"});
    REQUIRE(loaded.model.objects.size() == 2);
    const ModelVolume& painted = *loaded.model.objects[0]->volumes.front();
    CHECK(extruder(painted) == 4);
    CHECK(paintings(painted) == Strings{"4", "0C", "", "0C482"});
    // An object without an extruder in the file is printed with the first one.
    CHECK(extruder(*loaded.model.objects[1]->volumes.front()) == 1);
}

TEST_CASE_METHOD(
    ForeignColorsFixture,
    "Extruders of parts of a BambuStudio object",
    "[3mf][foreign_colors]"
)
{
    const std::string components =
        "<object id=\"3\" type=\"model\"><components><component objectid=\"1\"/>"
        "<component objectid=\"2\"/></components></object>";
    std::string model = make_model(make_object(1, {}) + make_object(2, {}) + components, 0);
    model.replace(model.find("<build>"), 7, "<build><item objectid=\"3\"/>");

    const Loaded3MF loaded = load_sliced(
        model,
        FOUR_FILAMENTS,
        "<config><object id=\"3\"><metadata key=\"extruder\" value=\"2\"/>"
        "<part id=\"1\" subtype=\"normal_part\"><metadata key=\"extruder\" value=\"3\"/></part>"
        "<part id=\"2\" subtype=\"normal_part\"/></object></config>"
    );

    REQUIRE(loaded.model.objects.size() == 1);
    const Domain::ModelVolumePtrs& volumes = loaded.model.objects.front()->volumes;
    REQUIRE(volumes.size() == 2);
    CHECK(extruder(*volumes[0]) == 3);
    CHECK(extruder(*volumes[1]) == 2);
}

TEST_CASE_METHOD(
    ForeignColorsFixture,
    "Damaged painting does not stop the loading",
    "[3mf][foreign_colors]"
)
{
    const Loaded3MF loaded = load_sliced(
        make_model(make_object(
            1,
            // Not a digit, digits after the end, the last read zeros missing, valid.
            {"paint_color=\"4X\"", "paint_color=\"44\"", "paint_color=\"81\"", "paint_color=\"8\""}
        )),
        FOUR_FILAMENTS
    );

    const ModelVolume& volume = *loaded.model.objects.front()->volumes.front();
    CHECK(paintings(volume) == Strings{"", "", "081", "8"});
}

TEST_CASE_METHOD(ForeignColorsFixture, "More filaments used than named", "[3mf][foreign_colors]")
{
    const Loaded3MF loaded = load_sliced(
        make_model(make_object(1, {"paint_color=\"1C\"", "", "", ""})),
        R"({"filament_colour": ["#FF0000", "unreadable"]})"
    );

    REQUIRE(loaded.file_colors.size() == 4);
    CHECK(colors(loaded)[1] == "#000000 unused");
    CHECK(loaded.file_colors[3].used);
}

TEST_CASE_METHOD(
    ForeignColorsFixture,
    "Damaged settings of a foreign file are ignored",
    "[3mf][foreign_colors]"
)
{
    const Loaded3MF loaded =
        load_sliced(make_model(make_object(1, {"paint_color=\"4\"", "", "", ""})), "{", "<config");

    REQUIRE(loaded.model.objects.size() == 1);
    CHECK(loaded.file_colors.empty());
    CHECK_FALSE(loaded.model.objects.front()->volumes.front()->is_mm_painted());
}
