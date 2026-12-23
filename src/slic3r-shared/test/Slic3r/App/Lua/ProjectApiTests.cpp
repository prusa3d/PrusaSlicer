#include "Slic3r/App/Lua/ProjectApi.hpp"

#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/ScopedThreadDispatcher.hpp"
#include "Slic3r/TestUtils/TestData.hpp"

using namespace Slic3r;

namespace {

/**
 * @brief Provides one font, which is never rasterized. ProjectApi needs a loadable one.
 */
class SingleFontManager final : public Biz::Emboss::IFontManager
{
public:
    const Domain::FontList& get_fonts() override
    {
        return m_fonts;
    }

    std::unique_ptr<const Domain::FontFile> open(const Domain::FontDescriptor&) override
    {
        return std::make_unique<const Domain::FontFile>(
            std::make_unique<std::vector<unsigned char>>(1),
            std::vector<Domain::FontFile::Info>{}
        );
    }

    Descriptor get_current_descriptor(const Domain::FontDescriptor& other_descriptor) override
    {
        return other_descriptor;
    }

    Domain::FontDescriptor::Type get_current_type() const override
    {
        return Domain::FontDescriptor::Type::file_path;
    }

    Domain::FontList create_favorit() override
    {
        return m_fonts;
    }

private:
    Domain::FontList m_fonts{{"Test font", "test.ttf", Domain::FontDescriptor::Type::file_path}};
};

struct ProjectApiFixture
{
    ProjectApiFixture()
    {
        set_data_dir(Tests::get_datadir().string());
        project_interactor.preset_interactor().load_preset_bundle(
            Biz::Preset::IO::BundlePaths::make_test_runtime(Tests::get_datadir())
        );
        project_interactor.new_project();
    }

    /**
     * @brief Runs a script that adds one object and returns that object.
     */
    const Domain::ModelObject& add_object(const std::string& script)
    {
        App::Lua::ProjectApi
            project_api{project_interactor, font_manager, font_manager.create_favorit()};
        Biz::Lua::LuaEngine lua;
        lua.open_registry(
            [&project_api](Biz::Lua::LuaEngine& engine) { project_api.register_api(engine); }
        );
        REQUIRE(lua.run_script(script).valid());

        const Domain::Project& project = project_interactor.selected_project();
        REQUIRE(project.model().objects.size() == 1);
        return *project.model().objects.front();
    }

    Domain::Workbench workbench;
    App::Platform::StdMainThreadDispatcher dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{dispatcher};
    Tests::JobManagerScope job_manager_scope{dispatcher};
    App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    Biz::ProjectInteractor project_interactor{workbench, dispatcher, thumbnail_image_generator};
    SingleFontManager font_manager;
    Tests::ScopedThreadDispatcher thread_dispatcher{dispatcher};
};

} // namespace

TEST_CASE_METHOD(ProjectApiFixture, "Lua add_object names the object and its volumes", "[lua]")
{
    SECTION("The name of the object definition goes to the object and its main volume")
    {
        const Domain::ModelObject& object = add_object(R"(
            api.project:add_object{mesh = api.make_cube(10, 10, 10), name = "Box"}
        )");

        CHECK(object.name == "Box");
        REQUIRE(object.volumes.size() == 1);
        CHECK(object.volumes.front()->name == "Box");
    }

    SECTION("Every other volume has its own name")
    {
        const Domain::ModelObject& object = add_object(R"(
            api.project:add_object{
                mesh = api.make_cube(10, 10, 10),
                name = "Box",
                other_volumes = {
                    {mesh = api.make_cube(5, 5, 5), name = "Label"},
                    {mesh = api.make_cube(2, 2, 2)},
                },
            }
        )");

        CHECK(object.name == "Box");
        REQUIRE(object.volumes.size() == 3);
        CHECK(object.volumes[0]->name == "Box");
        CHECK(object.volumes[1]->name == "Label");
        CHECK(object.volumes[2]->name.empty());
    }

    SECTION("Without a name the object and its volume stay unnamed")
    {
        const Domain::ModelObject& object = add_object(R"(
            api.project:add_object{mesh = api.make_cube(10, 10, 10)}
        )");

        CHECK(object.name.empty());
        REQUIRE(object.volumes.size() == 1);
        CHECK(object.volumes.front()->name.empty());
    }

    SECTION("A name that is not a string is ignored")
    {
        const Domain::ModelObject& object = add_object(R"(
            api.project:add_object{mesh = api.make_cube(10, 10, 10), name = {}}
        )");

        CHECK(object.name.empty());
        REQUIRE(object.volumes.size() == 1);
        CHECK(object.volumes.front()->name.empty());
    }
}
