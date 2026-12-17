#include "Slic3r/Biz/ExtruderInteractor.hpp"

#include "Preset/ProjectInteractorFixtures.hpp"

#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/Algorithms/TriangleSelector.hpp"
#include "Slic3r/Biz/Algorithms/VirtualExtruder.hpp"
#include "Slic3r/Biz/IColorsChangedListener.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "Slic3r/Domain/Workbench.hpp"

#include <catch2/catch_test_macros.hpp>

#include <set>

namespace {

/// A new project on a printer with several material slots.
struct ExtruderInteractorFixture : LoadedProjectInteractorFixture
{
    ExtruderInteractorFixture()
    {
        project_interactor.new_project();

        auto& presets     = project_interactor.preset_interactor();
        const auto& items = presets.printer_configs().items();
        for (size_t i = 0, n = items.size(); i < n; ++i) {
            const auto& hw_config =
                workbench.preset_bundle().printer_configs.at(items.at(i).hw_printer_config_id);
            if (hw_config.material_slot_count() > 1
                && !std::ranges::empty(presets.get_printer_presets(hw_config.id)))
            {
                select_printer_config(hw_config.id);
                return;
            }
        }
        FAIL("No printer with several material slots");
    }

    const Slic3r::Domain::Preset::SelectedPreset& selected_preset()
    {
        return project_interactor.preset_interactor().selected_printer_preset();
    }

    /// Only the second extruder enabled.
    std::vector<bool> second_only()
    {
        std::vector<bool> enabled(selected_preset().materials.size());
        enabled.at(1) = true;
        return enabled;
    }
};

/// Counts the notifications that arrive while a mix still uses a slot the printer lacks.
struct StaleMixProbe :
    Slic3r::Biz::Preset::IPresetChangedListener,
    Slic3r::Biz::IColorsChangedListener
{
    explicit StaleMixProbe(Slic3r::Biz::ProjectInteractor& project_interactor) :
        project_interactor(project_interactor)
    {}

    void on_preset_selection_changed(
        Slic3r::Domain::SelectionId,
        Slic3r::Domain::SelectionId,
        Slic3r::Biz::Preset::PresetItemType
    ) override
    {
        check();
    }

    void on_colors_changed(
        Slic3r::Domain::SelectionId,
        Slic3r::Domain::SelectionId,
        const std::vector<Slic3r::Domain::ColorRGB>&
    ) override
    {
        ++color_calls;
        check();
    }

    void check()
    {
        const Slic3r::Domain::ConfigContainer& config_container =
            project_interactor.selected_config_container();
        const auto slot_count = static_cast<unsigned int>(
            config_container.selected_preset().hw_config.material_slot_count()
        );
        ++calls;
        if (Slic3r::Biz::Algorithms::VirtualExtruder::
                compatible_virtual_extruders(config_container.virtual_extruders(), slot_count)
            != config_container.virtual_extruders())
        {
            ++stale_calls;
        }
    }

    Slic3r::Biz::ProjectInteractor& project_interactor;
    size_t calls{0};
    size_t color_calls{0};
    size_t stale_calls{0};
};

/// A bare project put into the workbench, with one printer group on default presets.
struct ExtruderUsageFixture : BaseProjectInteractorFixture
{
    static constexpr Slic3r::Domain::SelectionId PROJECT_ID = 1000;

    ExtruderUsageFixture()
    {
        config_container =
            project()
                .config_containers()
                .emplace_back(std::make_unique<Slic3r::Domain::ConfigContainer>())
                .get();
    }

    Slic3r::Domain::Project& project()
    {
        return workbench.projects()[PROJECT_ID];
    }

    Slic3r::Domain::ModelObject& add_cube()
    {
        return add_cube(config_container->id().id);
    }

    Slic3r::Domain::ModelObject& add_cube(size_t config_container_id)
    {
        Slic3r::Domain::ModelObject* object = project().model().add_object();
        Slic3r::Biz::Algorithms::ModelObject::
            add_volume(object, Slic3r::Biz::Algorithms::TriangleMesh::make_cube(10., 10., 10.));
        object->add_instance()->set_last_bed({config_container_id, 0});
        return *object;
    }

    std::vector<Slic3r::Biz::ExtruderUsage> usages(const std::vector<bool>& enabled)
    {
        return project_interactor.extruder_interactor()
            .find_usages(PROJECT_ID, config_container->id().id, enabled);
    }

    Slic3r::Domain::ConfigContainer* config_container{nullptr};
};

} // namespace

TEST_CASE_METHOD(
    ExtruderUsageFixture,
    "Print settings use the first extruder by default",
    "[ExtruderInteractor]"
)
{
    SECTION("disabling it reports the features")
    {
        const std::vector<Slic3r::Biz::ExtruderUsage> found = usages({false, true});

        REQUIRE(found.size() == 1);
        CHECK(found.front().extruder_id == 1);
        CHECK(
            std::set<std::string>(found.front().features.begin(), found.front().features.end())
            == std::set<std::string>{
                "perimeter_extruder",
                "infill_extruder",
                "solid_infill_extruder",
                "support_material_extruder",
                "support_material_interface_extruder"
            }
        );
        CHECK(found.front().objects.empty());
    }

    SECTION("disabling another one reports nothing")
    {
        CHECK(usages({true, false}).empty());
    }
}

TEST_CASE_METHOD(
    ExtruderUsageFixture,
    "Uses of a disabled extruder in the model are found",
    "[ExtruderInteractor]"
)
{
    Slic3r::Domain::ModelObject& cube   = add_cube();
    Slic3r::Domain::ModelVolume& volume = *cube.volumes.front();
    const Slic3r::Domain::ElementRef cube_ref{cube.id().id};
    const Slic3r::Domain::ElementRef volume_ref{cube.id().id, 0, volume.id().id};
    const std::vector<bool> second_disabled{true, false, true};

    SECTION("object")
    {
        cube.object_settings.items.opt("extruder").set(2);

        const std::vector<Slic3r::Biz::ExtruderUsage> found = usages(second_disabled);

        REQUIRE(found.size() == 1);
        CHECK(found.front().extruder_id == 2);
        CHECK(found.front().objects == Slic3r::Domain::ElementRefs{cube_ref});
    }

    SECTION("object override")
    {
        cube.object_settings.overrides.set("support_material_extruder", 2);

        const std::vector<Slic3r::Biz::ExtruderUsage> found = usages(second_disabled);

        REQUIRE(found.size() == 1);
        CHECK(found.front().objects == Slic3r::Domain::ElementRefs{cube_ref});
    }

    SECTION("part")
    {
        volume.volume_settings.overrides.set("extruder", 2);

        const std::vector<Slic3r::Biz::ExtruderUsage> found = usages(second_disabled);

        REQUIRE(found.size() == 1);
        CHECK(found.front().objects == Slic3r::Domain::ElementRefs{volume_ref});
    }

    SECTION("height range")
    {
        const Slic3r::Domain::LayerHeightRange range{0., 5.};
        cube.layer_config_ranges[range].overrides.set("infill_extruder", 2);

        const std::vector<Slic3r::Biz::ExtruderUsage> found = usages(second_disabled);

        REQUIRE(found.size() == 1);
        CHECK(
            found.front().height_ranges
            == std::vector{Slic3r::Biz::HeightRangeRef{cube.id().id, range}}
        );
    }

    SECTION("painting")
    {
        Slic3r::Biz::Algorithms::TriangleSelector selector{volume.mesh()};
        selector.set_facet(0, Slic3r::Domain::TriangleSelector::TriangleStateType::Extruder2);
        volume.mm_segmentation_facets.set_data(selector.serialize());

        const std::vector<Slic3r::Biz::ExtruderUsage> found = usages(second_disabled);

        REQUIRE(found.size() == 1);
        CHECK(found.front().painted_volumes == Slic3r::Domain::ElementRefs{volume_ref});
    }

    SECTION("an enabled extruder is not reported")
    {
        cube.object_settings.items.opt("extruder").set(3);

        CHECK(usages(second_disabled).empty());
    }

    SECTION("objects of another printer group are left out")
    {
        add_cube(config_container->id().id + 1).object_settings.items.opt("extruder").set(2);

        CHECK(usages(second_disabled).empty());
    }

    SECTION("an object never placed on a bed is reported")
    {
        Slic3r::Domain::ModelObject& unplaced = add_cube(0);
        unplaced.object_settings.items.opt("extruder").set(2);

        const std::vector<Slic3r::Biz::ExtruderUsage> found = usages(second_disabled);

        REQUIRE(found.size() == 1);
        CHECK(
            found.front().objects
            == Slic3r::Domain::ElementRefs{Slic3r::Domain::ElementRef{unplaced.id().id}}
        );
    }
}

TEST_CASE_METHOD(
    ExtruderUsageFixture,
    "A mix is a use of every disabled extruder it contains",
    "[ExtruderInteractor]"
)
{
    config_container->virtual_extruders() = {
        Slic3r::Domain::VirtualExtruder{.id = 4, .components = {{1, 0.5}, {2, 0.5}}},
        Slic3r::Domain::VirtualExtruder{.id = 5, .components = {{1, 0.5}, {3, 0.5}}},
    };
    Slic3r::Domain::ModelObject& cube = add_cube();
    cube.object_settings.items.opt("extruder").set(4);

    const std::vector<Slic3r::Biz::ExtruderUsage> found = usages({true, false, true});

    REQUIRE(found.size() == 1);
    CHECK(found.front().extruder_id == 2);
    CHECK(found.front().virtual_extruders == std::vector<unsigned int>{4});
    CHECK(
        found.front().objects
        == Slic3r::Domain::ElementRefs{Slic3r::Domain::ElementRef{cube.id().id}}
    );

    const std::vector<Slic3r::Biz::ExtruderUsage> both = usages({false, false, true});

    REQUIRE(both.size() == 2);
    CHECK(both.front().virtual_extruders == std::vector<unsigned int>{4, 5});
    CHECK(both.front().objects.size() == 1);
    CHECK(both.back().virtual_extruders == std::vector<unsigned int>{4});
    CHECK(both.back().objects.empty());
}

TEST_CASE_METHOD(
    ExtruderInteractorFixture,
    "Merging extruders re-points their uses",
    "[ExtruderInteractor]"
)
{
    using Slic3r::Domain::CustomGCode::Type;

    Slic3r::Domain::ConfigContainer& config_container =
        project_interactor.selected_config_container();
    Slic3r::Domain::BedInstance& bed = *config_container.bed_instances().front();
    bed.custom_gcode =
        Slic3r::Domain::CustomGCode::Info{.gcodes = {{1., Type::ToolChange, 1, {}, {}}}};

    const auto merge = [&](const Slic3r::Biz::ExtruderTargets& targets, std::vector<bool> enabled)
    {
        project_interactor.extruder_interactor().merge_extruders(
            project_interactor.selected_project_id(),
            config_container.id().id,
            targets,
            std::move(enabled)
        );
    };

    Slic3r::Domain::ModelObject* object =
        project_interactor.selected_project().model().add_object();
    object->add_instance()->set_last_bed({config_container.id().id, bed.id().id});
    object->object_settings.items.opt("extruder").set(1);
    object->object_settings.overrides.set("perimeter_extruder", 1);
    object->object_settings.overrides.enable("fill_density");

    SECTION("with a target")
    {
        merge({{1, 2}}, second_only());

        const auto& print = selected_preset().print.config_box().items;
        CHECK(print.opt("perimeter_extruder").get<int>() == 2);
        CHECK(print.opt("infill_extruder").get<int>() == 2);
        CHECK(print.opt("solid_infill_extruder").get<int>() == 2);
        CHECK(object->object_settings.items.opt("extruder").get<int>() == 2);
        CHECK(object->object_settings.overrides.get("perimeter_extruder")->get<int>() == 2);
        CHECK(bed.custom_gcode->gcodes.front().extruder == 2);
        CHECK_FALSE(selected_preset().is_extruder_enabled(0));
        CHECK(selected_preset().is_extruder_enabled(1));
    }

    using Slic3r::Domain::VirtualExtruder;

    const auto mix_id  = static_cast<unsigned int>(selected_preset().materials.size() + 1);
    const auto set_mix = [&](VirtualExtruder mix)
    {
        mix.id = mix_id;
        REQUIRE(
            project_interactor.extruder_interactor()
                .set_virtual_extruders(
                    project_interactor.selected_project_id(),
                    config_container.id().id,
                    {mix}
                )
                .has_value()
        );
        object->object_settings.items.opt("extruder").set(static_cast<int>(mix_id));
    };
    const auto mix = [&]() -> const VirtualExtruder&
    {
        REQUIRE(config_container.virtual_extruders().size() == 1);
        return config_container.virtual_extruders().front();
    };
    const std::vector<bool> without_first{false, true, true, true};

    SECTION("a mix left with one extruder is removed")
    {
        set_mix({.components = {{1, 0.5}, {2, 0.5}}});

        merge({{1, 2}}, second_only());

        CHECK(config_container.virtual_extruders().empty());
        CHECK(object->object_settings.items.opt("extruder").get<int>() == 2);
    }

    SECTION("a mix follows the target")
    {
        set_mix({.color = "#112233", .components = {{1, 0.5}, {2, 0.5}}});

        merge({{1, 3}}, without_first);

        CHECK(mix() == VirtualExtruder{.id = mix_id, .components = {{3, 0.5}, {2, 0.5}}});
        CHECK(object->object_settings.items.opt("extruder").get<int>() == static_cast<int>(mix_id));
    }

    SECTION("ratios of mixed extruders that meet are summed")
    {
        set_mix({.components = {{1, 0.4}, {2, 0.3}, {3, 0.3}}});

        merge({{1, 2}}, without_first);

        CHECK(mix().components == Slic3r::Domain::VirtualExtruderComponents{{2, 0.7}, {3, 0.3}});
    }

    SECTION("two disabled extruders of a mix follow their targets")
    {
        set_mix({.components = {{1, 0.5}, {2, 0.5}}});

        merge({{1, 3}, {2, 4}}, {false, false, true, true});

        CHECK(mix().components == Slic3r::Domain::VirtualExtruderComponents{{3, 0.5}, {4, 0.5}});
    }

    SECTION("a gradient follows the target")
    {
        set_mix({.gradient = Slic3r::Domain::VirtualExtruderGradient{{}, {}, {{1, 0.}, {2, 1.}}}});

        merge({{1, 3}}, without_first);

        CHECK(
            mix().gradient->stops == Slic3r::Domain::VirtualExtruderGradientStops{{3, 0.}, {2, 1.}}
        );
    }

    SECTION("a mix of enabled extruders is left alone")
    {
        set_mix({.color = "#112233", .components = {{2, 0.5}, {3, 0.5}}});

        merge({{1, 2}}, without_first);

        CHECK(mix().color == "#112233");
    }

    SECTION("painting follows the target")
    {
        using Slic3r::Domain::TriangleSelector::TriangleStateType;

        Slic3r::Biz::Algorithms::ModelObject::
            add_volume(object, Slic3r::Biz::Algorithms::TriangleMesh::make_cube(10., 10., 10.));
        Slic3r::Domain::ModelVolume& volume = *object->volumes.front();
        Slic3r::Biz::Algorithms::TriangleSelector selector{volume.mesh()};
        selector.set_facet(0, TriangleStateType::Extruder1);
        volume.mm_segmentation_facets.set_data(selector.serialize());

        merge({{1, 2}}, second_only());

        const std::vector<bool>& used_states = volume.mm_segmentation_facets.get_data().used_states;
        CHECK_FALSE(used_states[static_cast<size_t>(TriangleStateType::Extruder1)]);
        CHECK(used_states[static_cast<size_t>(TriangleStateType::Extruder2)]);
    }

    SECTION("nothing to merge only enables")
    {
        std::vector<bool> first_two(selected_preset().materials.size());
        first_two.at(0) = true;
        first_two.at(1) = true;

        merge({}, first_two);

        CHECK(selected_preset().print.config_box().items.opt("perimeter_extruder").get<int>() == 1);
        CHECK(object->object_settings.items.opt("extruder").get<int>() == 1);
        CHECK(selected_preset().is_extruder_enabled(1));
    }
}

TEST_CASE_METHOD(
    ExtruderInteractorFixture,
    "Listeners of a printer switch see the mixes adapted to the new printer",
    "[ExtruderInteractor]"
)
{
    Slic3r::Domain::ConfigContainer& config_container =
        project_interactor.selected_config_container();
    REQUIRE(
        project_interactor.extruder_interactor()
            .set_virtual_extruders(
                project_interactor.selected_project_id(),
                config_container.id().id,
                {Slic3r::Domain::VirtualExtruder{.id = 5, .components = {{3, 0.5}, {4, 0.5}}}}
            )
            .has_value()
    );

    StaleMixProbe probe{project_interactor};
    project_interactor.preset_interactor()
        .add_listener<Slic3r::Biz::Preset::IPresetChangedListener>(&probe);
    project_interactor.project_settings_interactor()
        .add_listener<Slic3r::Biz::IColorsChangedListener>(&probe);

    select_printer_config(find_printer_config_id("c1-default"));

    project_interactor.preset_interactor()
        .remove_listener<Slic3r::Biz::Preset::IPresetChangedListener>(&probe);
    project_interactor.project_settings_interactor()
        .remove_listener<Slic3r::Biz::IColorsChangedListener>(&probe);

    CHECK(config_container.virtual_extruders().empty());
    CHECK(probe.calls > 0);
    CHECK(probe.color_calls > 0);
    CHECK(probe.stale_calls == 0);
}

TEST_CASE_METHOD(
    ExtruderInteractorFixture,
    "Extruders used by a project without stored flags get enabled",
    "[ExtruderInteractor]"
)
{
    using Slic3r::Domain::CustomGCode::Type;
    using Slic3r::Domain::TriangleSelector::TriangleStateType;

    Slic3r::Domain::ConfigContainer& config_container =
        project_interactor.selected_config_container();
    Slic3r::Domain::ConfigBox& print =
        config_container.mutable_selected_preset().print.config_box();
    Slic3r::Domain::ModelObject* object =
        project_interactor.selected_project().model().add_object();
    object->add_instance();
    Slic3r::Biz::Algorithms::ModelObject::
        add_volume(object, Slic3r::Biz::Algorithms::TriangleMesh::make_cube(10., 10., 10.));
    Slic3r::Domain::ModelVolume& volume = *object->volumes.front();

    const auto enabled_after_scan = [&]() -> const std::vector<bool>&
    {
        project_interactor.extruder_interactor().enable_used_extruders(
            project_interactor.selected_project_id()
        );
        return selected_preset().enabled_extruders;
    };

    REQUIRE(selected_preset().materials.size() == 4);
    REQUIRE(selected_preset().enabled_extruders.empty());

    SECTION("only the first is used")
    {
        CHECK(enabled_after_scan().empty());
    }

    SECTION("print setting")
    {
        print.items.opt("infill_extruder").set(3);

        CHECK(enabled_after_scan() == std::vector<bool>{true, false, true, false});
    }

    SECTION("object never placed on a bed")
    {
        object->object_settings.items.opt("extruder").set(2);

        CHECK(enabled_after_scan() == std::vector<bool>{true, true, false, false});
    }

    SECTION("part")
    {
        volume.volume_settings.overrides.set("extruder", 3);

        CHECK(enabled_after_scan() == std::vector<bool>{true, false, true, false});
    }

    SECTION("height range")
    {
        object->layer_config_ranges[{0., 5.}].overrides.set("infill_extruder", 4);

        CHECK(enabled_after_scan() == std::vector<bool>{true, false, false, true});
    }

    SECTION("painting")
    {
        Slic3r::Biz::Algorithms::TriangleSelector selector{volume.mesh()};
        selector.set_facet(0, TriangleStateType::Extruder2);
        volume.mm_segmentation_facets.set_data(selector.serialize());

        CHECK(enabled_after_scan() == std::vector<bool>{true, true, false, false});
    }

    SECTION("tool change")
    {
        config_container.bed_instances().front()->custom_gcode =
            Slic3r::Domain::CustomGCode::Info{.gcodes = {{1., Type::ToolChange, 4, {}, {}}}};

        CHECK(enabled_after_scan() == std::vector<bool>{true, false, false, true});
    }

    SECTION("a mix enables all its components")
    {
        REQUIRE(
            project_interactor.extruder_interactor()
                .set_virtual_extruders(
                    project_interactor.selected_project_id(),
                    config_container.id().id,
                    {Slic3r::Domain::VirtualExtruder{.id = 5, .components = {{2, 0.5}, {4, 0.5}}}}
                )
                .has_value()
        );

        CHECK(enabled_after_scan() == std::vector<bool>{true, true, false, true});
    }

    SECTION("the first extruder is not forced")
    {
        for (const char* key :
             {"perimeter_extruder",
              "infill_extruder",
              "solid_infill_extruder",
              "support_material_extruder",
              "support_material_interface_extruder"})
        {
            print.items.opt(key).set(2);
        }

        CHECK(enabled_after_scan() == std::vector<bool>{false, true, false, false});
    }

    SECTION("an extruder the printer does not have is ignored")
    {
        object->object_settings.items.opt("extruder").set(9);

        CHECK(enabled_after_scan().empty());
    }

    SECTION("stored flags are left alone")
    {
        project_interactor.preset_interactor().set_enabled_extruders(second_only());
        object->object_settings.items.opt("extruder").set(3);

        CHECK(enabled_after_scan() == second_only());
    }

    SECTION("used extruders are told whatever is enabled")
    {
        project_interactor.preset_interactor().set_enabled_extruders(second_only());
        object->object_settings.items.opt("extruder").set(3);

        CHECK(
            project_interactor.extruder_interactor()
                .used_extruders(project_interactor.selected_project_id(), config_container.id().id)
            == std::vector<bool>{true, false, true, false}
        );
    }
}

TEST_CASE_METHOD(
    BaseProjectInteractorFixture,
    "ExtruderInteractor tells which extruders are enabled",
    "[ExtruderInteractor]"
)
{
    using namespace Slic3r::Domain;

    const SelectionId project_id = 1000;

    ConfigContainer& config_container =
        *workbench.projects()[project_id].config_containers().emplace_back(
            std::make_unique<ConfigContainer>()
        );
    config_container.mutable_selected_preset().enabled_extruders = {true, false, true};
    config_container.virtual_extruders()                         = {
        VirtualExtruder{.id = 4, .components = {{1, 0.5}, {3, 0.5}}},
        VirtualExtruder{.id = 5, .components = {{1, 0.5}, {2, 0.5}}},
        VirtualExtruder{.id = 6, .gradient = VirtualExtruderGradient{.stops = {{3, 0.}, {1, 1.}}}},
        VirtualExtruder{.id = 7, .gradient = VirtualExtruderGradient{.stops = {{2, 0.}, {1, 1.}}}},
    };

    const Slic3r::Biz::ExtruderInteractor& interactor = project_interactor.extruder_interactor();
    const auto is_enabled                             = [&](unsigned int extruder_id)
    { return interactor.is_extruder_enabled(project_id, config_container.id().id, extruder_id); };

    SECTION("physical extruders follow the selected preset")
    {
        CHECK(is_enabled(1));
        CHECK_FALSE(is_enabled(2));
        CHECK(is_enabled(3));
        CHECK_FALSE(is_enabled(0));
        CHECK_FALSE(is_enabled(8));
    }

    SECTION("a virtual extruder needs all the extruders it mixes")
    {
        CHECK(is_enabled(4));
        CHECK_FALSE(is_enabled(5));
        CHECK(is_enabled(6));
        CHECK_FALSE(is_enabled(7));
    }

    SECTION("only the first extruder is enabled by default")
    {
        config_container.mutable_selected_preset().enabled_extruders.clear();

        CHECK(is_enabled(1));
        CHECK_FALSE(is_enabled(3));
        CHECK_FALSE(is_enabled(4));
    }

    SECTION("nothing is enabled in an unknown printer group")
    {
        CHECK_FALSE(interactor.is_extruder_enabled(project_id, INVALID_ID, 1));
        CHECK_FALSE(interactor.is_extruder_enabled(project_id + 1, config_container.id().id, 1));
    }
}
