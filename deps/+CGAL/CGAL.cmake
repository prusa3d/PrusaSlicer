add_cmake_project(
    CGAL
    URL      https://github.com/CGAL/cgal/releases/download/v6.2.1/CGAL-6.2.1-library.tar.xz
    URL_HASH SHA256=8e7ce1e30e8ffcb3e69d153c3a561bb1f38bbb4becd8e6544cbaa0fb2889af62
    CMAKE_ARGS -DCMAKE_POLICY_VERSION_MINIMUM=3.5
)

include(GNUInstallDirs)

set(DEP_CGAL_DEPENDS Boost GMP MPFR)
