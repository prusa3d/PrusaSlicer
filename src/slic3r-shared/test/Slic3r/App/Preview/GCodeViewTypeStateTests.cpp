#include "Slic3r/App/Preview/PreviewRenderModule.hpp"

#include <catch2/catch_test_macros.hpp>

using Slic3r::App::Preview::GCodeViewTypeState;
using Slic3r::App::libvgcode::ViewType;

TEST_CASE("G-code view type chosen by the user survives slicing", "[preview]")
{
    GCodeViewTypeState state;
    REQUIRE(state.update(ViewType::FeatureType, true) == ViewType::FeatureType);
    state.user_choice = ViewType::Speed;

    // Slicing again first loads a result without G-code which uses all the material slots.
    CHECK(state.update(ViewType::Tool, false) == ViewType::Tool);
    CHECK(state.update(ViewType::FeatureType, true) == ViewType::Speed);

    // A color change was added, the G-code needs another view.
    CHECK(state.update(ViewType::ColorPrint, true) == ViewType::ColorPrint);
}
