#include <catch2/catch_test_macros.hpp>

#include "libslic3r/Model.hpp"
#include "libslic3r/EmbossShape.hpp"
#include "libslic3r/NSVGUtils.hpp"
#include "libslic3r/Utils.hpp"
#include "libslic3r/Format/3mf.hpp"
#include "libslic3r/Format/STL.hpp"
#include "libslic3r/miniz_extension.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>

using namespace Slic3r;

SCENARIO("Reading 3mf file", "[3mf]") {
    GIVEN("umlauts in the path of the file") {
        Model model;
        WHEN("3mf model is read") {
        	std::string path = std::string(TEST_DATA_DIR) + "/test_3mf/Geräte/Büchse.3mf";
        	DynamicPrintConfig config;
            ConfigSubstitutionContext ctxt{ ForwardCompatibilitySubstitutionRule::Disable };
            boost::optional<Semver> version;
            bool ret = load_3mf(path.c_str(), config, ctxt, &model, false, version);
            THEN("load should succeed") {
                REQUIRE(ret);
            }
        }
    }
}

SCENARIO("Export+Import geometry to/from 3mf file cycle", "[3mf]") {
    GIVEN("world vertices coordinates before save") {
        // load a model from stl file
        Model src_model;
        std::string src_file = std::string(TEST_DATA_DIR) + "/test_3mf/Prusa.stl";
        load_stl(src_file.c_str(), &src_model);
        src_model.add_default_instances();

        ModelObject* src_object = src_model.objects.front();

        // apply generic transformation to the 1st volume
        Geometry::Transformation src_volume_transform;
        src_volume_transform.set_offset({ 10.0, 20.0, 0.0 });
        src_volume_transform.set_rotation({ Geometry::deg2rad(25.0), Geometry::deg2rad(35.0), Geometry::deg2rad(45.0) });
        src_volume_transform.set_scaling_factor({ 1.1, 1.2, 1.3 });
        src_volume_transform.set_mirror({ -1.0, 1.0, -1.0 });
        src_object->volumes.front()->set_transformation(src_volume_transform);

        // apply generic transformation to the 1st instance
        Geometry::Transformation src_instance_transform;
        src_instance_transform.set_offset({ 5.0, 10.0, 0.0 });
        src_instance_transform.set_rotation({ Geometry::deg2rad(12.0), Geometry::deg2rad(13.0), Geometry::deg2rad(14.0) });
        src_instance_transform.set_scaling_factor({ 0.9, 0.8, 0.7 });
        src_instance_transform.set_mirror({ 1.0, -1.0, -1.0 });
        src_object->instances.front()->set_transformation(src_instance_transform);

        WHEN("model is saved+loaded to/from 3mf file") {
            // save the model to 3mf file
            std::string test_file = std::string(TEST_DATA_DIR) + "/test_3mf/prusa.3mf";
            store_3mf(test_file.c_str(), &src_model, nullptr, false);

            // load back the model from the 3mf file
            Model dst_model;
            DynamicPrintConfig dst_config;
            {
                ConfigSubstitutionContext ctxt{ ForwardCompatibilitySubstitutionRule::Disable };
                boost::optional<Semver> version;
                load_3mf(test_file.c_str(), dst_config, ctxt, &dst_model, false, version);
            }
            boost::filesystem::remove(test_file);

            // compare meshes
            TriangleMesh src_mesh = src_model.mesh();
            TriangleMesh dst_mesh = dst_model.mesh();

            bool res = src_mesh.its.vertices.size() == dst_mesh.its.vertices.size();
            if (res) {
                for (size_t i = 0; i < dst_mesh.its.vertices.size(); ++i) {
                    res &= dst_mesh.its.vertices[i].isApprox(src_mesh.its.vertices[i]);
                }
            }
            THEN("world vertices coordinates after load match") {
                REQUIRE(res);
            }
        }
    }
}

SCENARIO("2D convex hull of sinking object", "[3mf]") {
    GIVEN("model") {
        // load a model
        Model model;
        std::string src_file = std::string(TEST_DATA_DIR) + "/test_3mf/Prusa.stl";
        load_stl(src_file.c_str(), &model);
        model.add_default_instances();

        WHEN("model is rotated, scaled and set as sinking") {
            ModelObject* object = model.objects.front();
            object->center_around_origin(false);

            // set instance's attitude so that it is rotated, scaled and sinking
            ModelInstance* instance = object->instances.front();
            instance->set_rotation(X, -M_PI / 4.0);
            instance->set_offset(Vec3d::Zero());
            instance->set_scaling_factor({ 2.0, 2.0, 2.0 });

            // calculate 2D convex hull
            Polygon hull_2d = object->convex_hull_2d(instance->get_transformation().get_matrix());

            // verify result
            Points result = {
                { -91501496, -15914144 },
                { 91501496, -15914144 },
                { 91501496, 4243 },
                { 78229680, 4246883 },
                { 56898100, 4246883 },
                { -85501496, 4242641 },
                { -91501496, 4243 }
            };

            // Allow 1um error due to floating point rounding.
            bool res = hull_2d.points.size() == result.size();
            if (res)
                for (size_t i = 0; i < result.size(); ++ i) {
                    const Point &p1 = result[i];
                    const Point &p2 = hull_2d.points[i];
                    if (std::abs(p1.x() - p2.x()) > 1 || std::abs(p1.y() - p2.y()) > 1) {
                        res = false;
                        break;
                    }
                }

            THEN("2D convex hull should match with reference") {
                REQUIRE(res);
            }
        }
    }
}

// Returns true if any entry of the zip archive contains the needle.
static bool zip_contains(const std::string &zip_path, const std::string &needle)
{
    mz_zip_archive archive;
    mz_zip_zero_struct(&archive);
    REQUIRE(open_zip_reader(&archive, zip_path));
    bool found = false;
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&archive) && !found; ++i) {
        size_t size = 0;
        void *data = mz_zip_reader_extract_to_heap(&archive, i, &size, 0);
        if (data != nullptr) {
            found = std::string_view(static_cast<const char *>(data), size).find(needle) != std::string_view::npos;
            mz_free(data);
        }
    }
    close_zip_reader(&archive);
    return found;
}

// PD-31239: The local SVG path stored in a project must not be read from disk without user action.
SCENARIO("Local path of an embossed SVG is not read from disk implicitly", "[3mf]") {
    namespace fs = boost::filesystem;
    const fs::path tmp_dir = fs::temp_directory_path() / fs::unique_path("prusaslicer_3mf_svg_%%%%-%%%%-%%%%");
    fs::create_directories(tmp_dir);
    // Catch2 runs the scenario once per leaf section and leaves it at the first failed REQUIRE.
    ScopeGuard remove_tmp_dir([&tmp_dir]() { boost::system::error_code ec; fs::remove_all(tmp_dir, ec); });

    // A local file which must not end up in any saved 3MF.
    const std::string secret = "PD-31239 local file which must not be embedded";
    const std::string secret_path = (tmp_dir / "secret.txt").string();
    {
        boost::nowide::ofstream f(secret_path);
        f << secret;
    }
    const std::string out_path = (tmp_dir / "out.3mf").string();

    Model model;
    ModelObject *object = model.add_object("cube", "", TriangleMesh(its_make_cube(10., 10., 10.)));
    object->add_instance();
    ModelVolume *volume = object->volumes.front();
    volume->emboss_shape = EmbossShape{};

    GIVEN("svg without data in memory, its path pointing to a local file") {
        // This is the state a crafted project used to produce: the entry named by path_in_3mf is missing
        // in the archive, so file_data stays empty.
        volume->emboss_shape->svg_file = EmbossShape::SvgFile{secret_path, "3D/missing.svg"};

        WHEN("the model is stored to 3mf") {
            REQUIRE(store_3mf(out_path.c_str(), &model, nullptr, false));
            THEN("the local file is not embedded into the archive") {
                CHECK_FALSE(zip_contains(out_path, secret));
            }
        }
        WHEN("the svg image is initialized") {
            EmbossShape::SvgFile &svg = *volume->emboss_shape->svg_file;
            const NSVGimage *image = init_image(svg);
            THEN("the local file is not read") {
                CHECK(image == nullptr);
                CHECK(svg.file_data == nullptr);
            }
        }
    }

    GIVEN("svg with data in memory and a local path") {
        const std::string svg_data = R"(<svg xmlns="http://www.w3.org/2000/svg"><path d="M0 0 L10 0 L10 10 Z"/></svg>)";
        EmbossShape::SvgFile svg{secret_path, "3D/shape.svg"};
        svg.file_data = std::make_shared<std::string>(svg_data);
        volume->emboss_shape->svg_file = std::move(svg);

        WHEN("the model is stored to 3mf and loaded back") {
            REQUIRE(store_3mf(out_path.c_str(), &model, nullptr, false));
            Model dst_model;
            DynamicPrintConfig dst_config;
            ConfigSubstitutionContext ctxt{ ForwardCompatibilitySubstitutionRule::Disable };
            boost::optional<Semver> version;
            REQUIRE(load_3mf(out_path.c_str(), dst_config, ctxt, &dst_model, false, version));
            REQUIRE(dst_model.objects.size() == 1);
            REQUIRE(dst_model.objects.front()->volumes.size() == 1);
            const std::optional<EmbossShape> &es = dst_model.objects.front()->volumes.front()->emboss_shape;
            REQUIRE(es.has_value());
            REQUIRE(es->svg_file.has_value());
            const EmbossShape::SvgFile &loaded = *es->svg_file;

            THEN("svg data are loaded from the archive") {
                REQUIRE(loaded.file_data != nullptr);
                CHECK(*loaded.file_data == svg_data);
                CHECK(loaded.path_in_3mf == "3D/shape.svg");
            }
            THEN("the local path is kept, so that the user can reload the file") {
                CHECK(loaded.path == secret_path);
            }
        }
    }
}
