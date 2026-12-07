#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/Utils/LocalPath.hpp"

using Slic3r::Biz::Utils::is_local_path;

TEST_CASE("is_local_path refuses paths whose access may connect to a remote server", "[Utils]")
{
    CHECK(is_local_path(""));
    CHECK(is_local_path("model.stl"));
    CHECK(is_local_path("dir/model.stl"));
#ifdef _WIN32
    CHECK(is_local_path("C:\\Users\\user\\model.stl"));
    CHECK(is_local_path("C:/Users/user/model.stl"));
    CHECK(is_local_path("C:model.stl"));
    CHECK(is_local_path("dir\\model.stl"));
    CHECK_FALSE(is_local_path("\\\\server\\share\\model.stl"));
    CHECK_FALSE(is_local_path("//server/share/model.stl"));
    CHECK_FALSE(is_local_path("\\/server/share/model.stl"));
    CHECK_FALSE(is_local_path("\\\\server@SSL\\DavWWWRoot\\model.stl"));
    CHECK_FALSE(is_local_path("\\\\?\\UNC\\server\\share\\model.stl"));
    CHECK_FALSE(is_local_path("\\\\.\\pipe\\name"));
    CHECK_FALSE(is_local_path("\\??\\UNC\\server\\share\\model.stl"));
    CHECK_FALSE(is_local_path(" \\\\server\\share\\model.stl"));
    CHECK_FALSE(is_local_path("\\Users\\user\\model.stl"));
#else
    // Not checked on other platforms.
    CHECK(is_local_path("/home/user/model.stl"));
    CHECK(is_local_path("//server/share/model.stl"));
#endif
}
