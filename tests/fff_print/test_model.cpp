#include <catch2/catch_test_macros.hpp>

#include "libslic3r/libslic3r.h"
#include "libslic3r/Model.hpp"
#include <arrange-wrapper/ModelArrange.hpp>

#include <boost/nowide/cstdio.hpp>
#include <boost/filesystem.hpp>

#include "test_data.hpp"

using namespace Slic3r;
using namespace Slic3r::Test;

SCENARIO("Model construction", "[Model]") {
    GIVEN("A Slic3r Model") {
		Slic3r::Model model;
        Slic3r::TriangleMesh sample_mesh = Slic3r::make_cube(20,20,20);
        Slic3r::DynamicPrintConfig config = Slic3r::DynamicPrintConfig::full_print_config();
        Slic3r::Print print;

        WHEN("Model object is added") {
            Slic3r::ModelObject *model_object = model.add_object();
            THEN("Model object list == 1") {
                REQUIRE(model.objects.size() == 1);
            }
            model_object->add_volume(sample_mesh);
            THEN("Model volume list == 1") {
                REQUIRE(model_object->volumes.size() == 1);
            }
            THEN("Model volume is a part") {
                REQUIRE(model_object->volumes.front()->is_model_part());
            }
            THEN("Mesh is equivalent to input mesh.") {
                REQUIRE(! sample_mesh.its.vertices.empty());
				const std::vector<Vec3f>& mesh_vertices = model_object->volumes.front()->mesh().its.vertices;
				Vec3f mesh_offset = model_object->volumes.front()->source.mesh_offset.cast<float>();
				for (size_t i = 0; i < sample_mesh.its.vertices.size(); ++ i) {
					const Vec3f &p1 = sample_mesh.its.vertices[i];
					const Vec3f  p2 = mesh_vertices[i] + mesh_offset;
					REQUIRE((p2 - p1).norm() < EPSILON);
				}
            }
            model_object->add_instance();
            arrange_objects(model,
                            arr2::to_arrange_bed(get_bed_shape(config), Point::new_scale(10, 10)),
                            arr2::ArrangeSettings{}.set_distance_from_objects(
                                min_object_distance(config)));

            model_object->ensure_on_bed();
			print.auto_assign_extruders(model_object);
			THEN("Print works?") {
				print.set_status_silent();
				print.apply(model, config);
				print.process();
				boost::filesystem::path temp = boost::filesystem::unique_path();
                print.export_gcode(temp.string(), nullptr, nullptr);
                REQUIRE(boost::filesystem::exists(temp));
				REQUIRE(boost::filesystem::is_regular_file(temp));
				REQUIRE(boost::filesystem::file_size(temp) > 0);
				boost::nowide::remove(temp.string().c_str());
			}
        }
    }
}

// PD-31239: The object name may come from a project file, it must not choose the directory of the exported file.
TEST_CASE("Object name is used as a file name only when proposing the export path", "[Model]") {
    namespace fs = boost::filesystem;
    const fs::path dir = fs::path("projects") / "dir";
    const auto same_path = [](const std::string &a, const fs::path &b) { return fs::path(a).make_preferred() == fs::path(b).make_preferred(); };

    Model model;
    ModelObject *object = model.add_object();
    object->add_instance();
    object->input_file = (dir / "project.3mf").string();

    object->name = "cube";
    CHECK(same_path(object->get_export_filename(), dir / "cube"));
    CHECK(same_path(model.propose_export_file_name_and_path(".gcode"), dir / "cube.gcode"));

    object->name = "/attacker/share/loot";
    CHECK(same_path(object->get_export_filename(), dir / "_attacker_share_loot"));
    object->name = "\\\\attacker\\share\\loot";
    CHECK(same_path(object->get_export_filename(), dir / "__attacker_share_loot"));
    object->name = "../../loot";
    CHECK(same_path(object->get_export_filename(), dir / ".._.._loot"));
    object->name = "..";
    CHECK(same_path(object->get_export_filename(), dir / "project.3mf"));
#ifdef _WIN32
    object->name = "C:loot";
    CHECK(same_path(object->get_export_filename(), dir / "C_loot"));
#endif

    object->input_file.clear();
    object->name = "/attacker/share/loot";
    CHECK(object->get_export_filename() == "_attacker_share_loot");
}
