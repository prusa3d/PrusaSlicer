#include "Slic3r/Biz/Algorithms/ColorMatching.hpp"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace Slic3r::Biz::Algorithms::ColorMatching;
using Slic3r::Domain::ColorRGB;

namespace {

ColorRGB rgb(int r, int g, int b)
{
    return {
        static_cast<unsigned char>(r),
        static_cast<unsigned char>(g),
        static_cast<unsigned char>(b)
    };
}

} // namespace

TEST_CASE("Color difference follows the perception", "[color_matching]")
{
    CHECK(color_difference(rgb(10, 20, 30), rgb(10, 20, 30)) == 0.);
    CHECK(
        color_difference(rgb(200, 0, 0), rgb(255, 0, 0))
        < color_difference(rgb(255, 140, 0), rgb(255, 0, 0))
    );
}

TEST_CASE("Colors are matched to the most similar targets", "[color_matching]")
{
    const std::vector<ColorRGB> targets{rgb(0, 0, 255), rgb(255, 255, 255), rgb(255, 0, 0)};
    CHECK(
        match_colors({rgb(250, 10, 10), rgb(0, 20, 200), rgb(240, 240, 250)}, targets)
        == std::vector<std::size_t>{2, 0, 1}
    );
}

TEST_CASE("Similar colors do not share a target while another one is free", "[color_matching]")
{
    // Both are the most similar to the blue target, the darker one is farther from it.
    const std::vector<ColorRGB> targets{rgb(0, 0, 255), rgb(0, 120, 220)};
    CHECK(
        match_colors({rgb(0, 0, 180), rgb(0, 0, 250)}, targets) == std::vector<std::size_t>{1, 0}
    );
}

TEST_CASE("Colors without a free target share the most similar one", "[color_matching]")
{
    const std::vector<ColorRGB> targets{rgb(255, 0, 0), rgb(0, 0, 255)};
    CHECK(
        match_colors({rgb(255, 0, 0), rgb(0, 0, 255), rgb(0, 0, 200), rgb(200, 0, 0)}, targets)
        == std::vector<std::size_t>{0, 1, 1, 0}
    );
}

TEST_CASE("Nothing is matched without targets", "[color_matching]")
{
    CHECK(match_colors({rgb(255, 0, 0)}, {}).empty());
    CHECK(match_colors({}, {rgb(255, 0, 0)}).empty());
}
