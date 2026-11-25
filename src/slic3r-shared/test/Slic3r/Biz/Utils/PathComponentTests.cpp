#include "Slic3r/Biz/Utils/PathComponent.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>

using Slic3r::Biz::Utils::is_safe_path_component;

TEST_CASE("A safe path component is a plain ASCII name", "[utils][path_component]")
{
    CHECK(is_safe_path_component("dev.leotrax3d.box-generator"));
    CHECK(is_safe_path_component("com.prusa3d.slicer.calibration"));
    CHECK(is_safe_path_component("1.0.0-beta.1+build.7"));
    CHECK(is_safe_path_component("prusa-research-fff"));
    CHECK(is_safe_path_component("PrusaResearchSLA"));
    CHECK(is_safe_path_component("test_repo"));
    CHECK(is_safe_path_component("0b5e6c1e-6d2f-4c57-9a0e-3f1f0c9b7a11"));
    CHECK(is_safe_path_component("a"));
    CHECK(is_safe_path_component(std::string(128, 'a')));
}

TEST_CASE("A safe path component cannot leave its directory", "[utils][path_component]")
{
    CHECK_FALSE(is_safe_path_component(""));
    CHECK_FALSE(is_safe_path_component("."));
    CHECK_FALSE(is_safe_path_component(".."));
    CHECK_FALSE(is_safe_path_component("../../canary"));
    CHECK_FALSE(is_safe_path_component("..\\..\\canary"));
    CHECK_FALSE(is_safe_path_component("/tmp/evil"));
    CHECK_FALSE(is_safe_path_component("C:\\evil"));
    CHECK_FALSE(is_safe_path_component("C:"));
    CHECK_FALSE(is_safe_path_component("a/b"));
    CHECK_FALSE(is_safe_path_component("a\\b"));
}

TEST_CASE("A safe path component keeps to its alphabet", "[utils][path_component]")
{
    CHECK_FALSE(is_safe_path_component(".hidden"));
    CHECK_FALSE(is_safe_path_component("-dash"));
    CHECK_FALSE(is_safe_path_component("_underscore"));
    CHECK_FALSE(is_safe_path_component("foo."));
    CHECK_FALSE(is_safe_path_component("a b"));
    CHECK_FALSE(is_safe_path_component("trailing "));
    CHECK_FALSE(is_safe_path_component("a*b"));
    CHECK_FALSE(is_safe_path_component("a?b"));
    CHECK_FALSE(is_safe_path_component("a<b"));
    CHECK_FALSE(is_safe_path_component("a|b"));
    CHECK_FALSE(is_safe_path_component("a\"b"));
    CHECK_FALSE(is_safe_path_component(std::string("a\nb")));
    CHECK_FALSE(is_safe_path_component(std::string("a\x7f" "b")));
    CHECK_FALSE(is_safe_path_component(std::string("a\0b", 3)));
    CHECK_FALSE(is_safe_path_component("v\xc3\xa9ndor"));
    CHECK_FALSE(is_safe_path_component("\xe9" "cole"));
    CHECK_FALSE(is_safe_path_component(std::string(129, 'a')));
}
