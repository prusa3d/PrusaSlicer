#include "Slic3r/Biz/Algorithms/LayerConfigRanges.hpp"

#include <catch2/catch_test_macros.hpp>

#include <limits>

using namespace Slic3r;
using namespace Slic3r::Biz::Algorithms::LayerConfigRanges;
using Domain::LayerHeightRange;

namespace {

constexpr double object_height = 20.;

Domain::LayerConfigRanges make_ranges()
{
    Domain::LayerConfigRanges ranges;
    ranges.try_emplace(LayerHeightRange{5., 10.});
    return ranges;
}

} // namespace

TEST_CASE(
    "A new height range is checked against the object and the other ranges",
    "[algorithms][layer-config-ranges]"
)
{
    const Domain::LayerConfigRanges ranges = make_ranges();

    SECTION("a range in a free place is accepted, also one that touches another")
    {
        CHECK_FALSE(find_range_error(ranges, {0., 5.}, object_height).has_value());
        CHECK_FALSE(find_range_error(ranges, {10., object_height}, object_height).has_value());
        CHECK_FALSE(find_range_error(ranges, {12., 13.}, object_height).has_value());
    }

    SECTION("each broken rule is reported")
    {
        const double infinity = std::numeric_limits<double>::infinity();

        CHECK(find_range_error(ranges, {0., infinity}, object_height) == RangeError::NotFinite);
        CHECK(find_range_error(ranges, {-1., 3.}, object_height) == RangeError::BelowZero);
        CHECK(find_range_error(ranges, {12., 21.}, object_height) == RangeError::AboveObject);
        CHECK(find_range_error(ranges, {12., 12.001}, object_height) == RangeError::TooThin);
        CHECK(find_range_error(ranges, {13., 12.}, object_height) == RangeError::TooThin);
    }

    SECTION("an overlap with another range is reported")
    {
        CHECK(find_range_error(ranges, {4., 6.}, object_height) == RangeError::Overlaps);
        CHECK(find_range_error(ranges, {6., 7.}, object_height) == RangeError::Overlaps);
        CHECK(find_range_error(ranges, {9., 12.}, object_height) == RangeError::Overlaps);
        CHECK(find_range_error(ranges, {0., object_height}, object_height) == RangeError::Overlaps);
        CHECK(find_range_error(ranges, {5., 10.}, object_height) == RangeError::Overlaps);
    }
}

TEST_CASE("A height range is found by its two heights", "[algorithms][layer-config-ranges]")
{
    const Domain::LayerConfigRanges ranges = make_ranges();

    CHECK(find_range(ranges, {5., 10.}) == ranges.begin());
    // The heights that a client sends back may differ by a rounding error.
    CHECK(find_range(ranges, {5.00001, 9.99999}) == ranges.begin());
    CHECK(find_range(ranges, {5., 11.}) == ranges.end());
    CHECK(find_range(ranges, {4., 10.}) == ranges.end());
}

TEST_CASE(
    "A height range that gets new heights may overlap only its own place",
    "[algorithms][layer-config-ranges]"
)
{
    Domain::LayerConfigRanges ranges = make_ranges();
    ranges.try_emplace(LayerHeightRange{12., 15.});
    const LayerHeightRange moved_range{5., 10.};

    CHECK_FALSE(find_range_error(ranges, {4., 11.}, object_height, moved_range).has_value());
    CHECK_FALSE(find_range_error(ranges, {6., 12.}, object_height, moved_range).has_value());
    CHECK(find_range_error(ranges, {6., 13.}, object_height, moved_range) == RangeError::Overlaps);
    CHECK(
        find_range_error(ranges, {6., 21.}, object_height, moved_range) == RangeError::AboveObject
    );
}

TEST_CASE(
    "A height range keeps its settings under new heights",
    "[algorithms][layer-config-ranges]"
)
{
    Domain::LayerConfigRanges ranges = make_ranges();
    ranges.at(LayerHeightRange{5., 10.}).overrides.set("perimeters", 4);
    ranges.try_emplace(LayerHeightRange{12., 15.});

    SECTION("the settings move with the range")
    {
        REQUIRE(change_range_heights(ranges, {5., 10.}, {6., 11.}));

        CHECK(ranges.size() == 2);
        CHECK_FALSE(ranges.contains(LayerHeightRange{5., 10.}));
        REQUIRE(ranges.contains(LayerHeightRange{6., 11.}));
        CHECK(ranges.at(LayerHeightRange{6., 11.}).overrides.get("perimeters").has_value());
    }

    SECTION("the same heights keep the range as it is")
    {
        CHECK(change_range_heights(ranges, {5., 10.}, {5., 10.}));

        CHECK(ranges.size() == 2);
        CHECK(ranges.at(LayerHeightRange{5., 10.}).overrides.get("perimeters").has_value());
    }

    SECTION("a range that does not exist is not changed")
    {
        CHECK_FALSE(change_range_heights(ranges, {1., 2.}, {2., 3.}));
        CHECK(ranges.size() == 2);
    }

    SECTION("the heights of another range are not taken")
    {
        CHECK_FALSE(change_range_heights(ranges, {5., 10.}, {12., 15.}));

        CHECK(ranges.size() == 2);
        CHECK(ranges.at(LayerHeightRange{5., 10.}).overrides.get("perimeters").has_value());
        CHECK_FALSE(ranges.at(LayerHeightRange{12., 15.}).overrides.get("perimeters").has_value());
    }
}
