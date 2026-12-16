#include "Slic3r/Biz/Algorithms/Model.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/ModelObject.hpp"

#include <boost/filesystem/path.hpp>
#include <catch2/catch_test_macros.hpp>

using Slic3r::Biz::Algorithms::Model::propose_export_file_name_and_path;
using Slic3r::Biz::Algorithms::ModelObject::get_export_filename;

// PD-31239: The object name may come from a project file, it must not choose the directory of the exported file.
TEST_CASE("Object name is used as a file name only when proposing the export path", "[algorithms]")
{
    namespace fs        = boost::filesystem;
    const fs::path dir  = fs::path("projects") / "dir";
    const auto same_path = [](const std::string& a, const fs::path& b) {
        return fs::path(a).make_preferred() == fs::path(b).make_preferred();
    };

    Slic3r::Domain::Model model;
    Slic3r::Domain::ModelObject* object = model.add_object();
    object->add_instance();
    object->input_file = (dir / "project.3mf").string();

    object->name = "cube";
    CHECK(same_path(get_export_filename(*object), dir / "cube"));
    CHECK(same_path(propose_export_file_name_and_path(model, ".gcode"), dir / "cube.gcode"));

    object->name = "/attacker/share/loot";
    CHECK(same_path(get_export_filename(*object), dir / "_attacker_share_loot"));
    object->name = "\\\\attacker\\share\\loot";
    CHECK(same_path(get_export_filename(*object), dir / "__attacker_share_loot"));
    object->name = "../../loot";
    CHECK(same_path(get_export_filename(*object), dir / ".._.._loot"));
    object->name = "..";
    CHECK(same_path(get_export_filename(*object), dir / "project.3mf"));
#ifdef _WIN32
    object->name = "C:loot";
    CHECK(same_path(get_export_filename(*object), dir / "C_loot"));
#endif

    object->input_file.clear();
    object->name = "/attacker/share/loot";
    CHECK(get_export_filename(*object) == "_attacker_share_loot");
}
