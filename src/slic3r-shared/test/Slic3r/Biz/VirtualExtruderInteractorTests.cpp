#include "Slic3r/Biz/VirtualExtruderInteractor.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "Slic3r/Domain/Workbench.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace Slic3r::Domain;
using Slic3r::Biz::VirtualExtruderInteractor;

TEST_CASE(
    "VirtualExtruderInteractor tells which extruders are enabled",
    "[VirtualExtruderInteractor]"
)
{
    const SelectionId project_id = 1;

    Workbench workbench;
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

    const VirtualExtruderInteractor interactor{workbench};
    const auto is_enabled = [&](unsigned int extruder_id)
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
