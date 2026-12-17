#pragma once

namespace Slic3r::App {

/**
 * @brief Copyright notice of a third-party library or font, shown by the AboutDialog
 */
struct LibraryCopyright
{
    const char* name;
    /**
     * @brief Text following the copyright sign, empty when the library states no copyright holder
     */
    const char* holder;
    const char* url;
};

/**
 * @brief Third-party libraries and fonts which are part of the application. The first block
 * keeps the order of the list shown by PrusaSlicer 2.9, the other libraries are sorted by name.
 * The notices are taken from the license files of the libraries.
 */
inline constexpr LibraryCopyright LIBRARY_COPYRIGHTS[]{
    {"wxWidgets", "1998-2005 Julian Smart, Robert Roebling et al", "https://www.wxwidgets.org/"},
    {"OpenGL", "1997-2019 The Khronos Group Inc", "https://www.opengl.org/"},
    {
        "GNU gettext",
        "1998, 2019 Free Software Foundation, Inc.",
        "https://www.gnu.org/software/gettext/",
    },
    {"PoEdit", "2019 Václav Slavík", "https://poedit.net/"},
    {"Dear ImGui", "2014-2026 Omar Cornut", "https://github.com/ocornut/imgui"},
    {"Eigen", "", "https://gitlab.com/libeigen/eigen"},
    {
        "ADMesh",
        "1995, 1996 Anthony D. Martin; 2013, 2014 ADMesh contributors",
        "https://admesh.readthedocs.io/en/latest/",
    },
    {"Anti-Grain Geometry", "2002-2005 Maxim Shemanarev (McSeem)", "http://antigrain.com"},
    {
        "Boost",
        "1998-2005 Beman Dawes, David Abrahams; 2004-2007 Rene Rivera",
        "https://www.boost.org/",
    },
    {"Clipper", "2010-2017 Angus Johnson", "http://www.angusj.com"},
    {
        "GLEW (The OpenGL Extension Wrangler Library)",
        "2002-2007 Milan Ikits; 2002-2007 Marcelo E. Magallon; 2002 Lev Povalahev",
        "https://github.com/nigels-com/glew",
    },
    {"libigl", "2013 Alec Jacobson and others", "https://libigl.github.io/"},
    {
        "Qhull",
        "1993-2020 C.B. Barber and The Geometry Center, University of Minnesota",
        "http://qhull.org/",
    },
    {"SemVer", "2015-2017 Tomas Aparicio", "https://semver.org/"},
    {"NanoSVG", "2013-14 Mikko Mononen", "https://github.com/memononen/nanosvg"},
    {
        "Miniz",
        "2013-2014 RAD Game Tools and Valve Software; "
        "2010-2014 Rich Geldreich and Tenacious Software LLC",
        "https://github.com/richgel999/miniz",
    },
    {
        "Expat",
        "1998-2000 Thai Open Source Software Center Ltd and Clark Cooper; "
        "2001-2025 Expat maintainers",
        "https://libexpat.github.io/",
    },
    {
        "Real-Time DXT1/DXT5 C compression library",
        "Based on original by fabian \"ryg\" giesen v1.04. Custom version, modified by Yann Collet",
        "https://github.com/Cyan4973/RygsDXTc",
    },
    {
        "fast_float",
        "Daniel Lemire, João Paulo Magalhaes and contributors",
        "https://github.com/fastfloat/fast_float",
    },
    {
        "CuraEngine (Arachne, etc.)",
        "2018-2023 Ultimaker B.V.",
        "https://github.com/Ultimaker/CuraEngine",
    },
    {
        "Open CASCADE Technology",
        "1999-2014 OPEN CASCADE SAS",
        "https://github.com/Open-Cascade-SAS/OCCT",
    },

    {"Arc Welder", "2021 Brad Hochgesang", "https://github.com/FormerLurker/ArcWelderLib"},
    {
        "Blosc",
        "2009-2018 Francesc Alted; 2019-present Blosc Development Team",
        "https://github.com/Blosc/c-blosc",
    },
    {"CGAL", "The CGAL Project", "https://www.cgal.org/"},
    {"cereal", "2013-2022 Randolph Voorhies, Shane Grant", "https://github.com/USCiLab/cereal"},
    {
        "CLI11",
        "2017-2025 University of Cincinnati, developed by Henry Schreiner",
        "https://github.com/CLIUtils/CLI11",
    },
    {"clonable_ptr", "2014-2019 Sebastien Rombauts", "https://github.com/SRombauts/shared_ptr"},
    {"cpptrace", "2023-2025 Jeremy Rifkin", "https://github.com/jeremy-rifkin/cpptrace"},
    {"curl", "1996-2026 Daniel Stenberg and many contributors", "https://curl.se/"},
    {
        "Eclipse Paho MQTT C",
        "Eclipse Paho project contributors",
        "https://github.com/eclipse-paho/paho.mqtt.c",
    },
    {
        "Eclipse Paho MQTT C++",
        "2013-2022 Frank Pagliughi",
        "https://github.com/eclipse/paho.mqtt.cpp",
    },
    {
        "{fmt}",
        "2012-present Victor Zverovich and {fmt} contributors",
        "https://github.com/fmtlib/fmt",
    },
    {"GLU libtess", "1991-2000 Silicon Graphics, Inc.", "https://cgit.freedesktop.org/mesa/glu/"},
    {"GMP", "Free Software Foundation, Inc.", "https://gmplib.org/"},
    {"heatshrink", "2013-2015 Scott Vokes", "https://github.com/atomicobject/heatshrink"},
    {"hidapi", "2010 Alan Ott, Signal 11 Software", "https://github.com/libusb/hidapi"},
    {
        "Imath",
        "Contributors to the OpenEXR Project",
        "https://github.com/AcademySoftwareFoundation/Imath",
    },
    {
        "ImGuizmo (navigation cube)",
        "2021 Cedric Guillemet",
        "https://github.com/CedricGuillemet/ImGuizmo",
    },
    {"JSON for Modern C++", "2013-2025 Niels Lohmann", "https://github.com/nlohmann/json"},
    {"libassert", "2021-2025 Jeremy Rifkin", "https://github.com/jeremy-rifkin/libassert"},
    {
        "libdeflate",
        "2016 Eric Biggers; 2024 Google LLC",
        "https://github.com/ebiggers/libdeflate",
    },
    {"libdwarf", "David Anderson", "https://github.com/davea42/libdwarf-code"},
    {
        "libjpeg-turbo",
        "1991-2020 Thomas G. Lane, Guido Vollbeding; 2009-2023 D. R. Commander",
        "https://libjpeg-turbo.org/",
    },
    {"libnest2d", "Tamás Mészáros", "https://github.com/tamasmeszaros/libnest2d"},
    {
        "libpng",
        "1995-2026 The PNG Reference Library Authors",
        "http://www.libpng.org/pub/png/libpng.html",
    },
    {"libspnav (Linux)", "John Tsiombikas", "https://github.com/FreeSpacenav/libspnav"},
    {"Lua", "1994-2025 Lua.org, PUC-Rio", "https://www.lua.org/"},
    {"magic_enum", "2019-2024 Daniil Goncharov", "https://github.com/Neargye/magic_enum"},
    {"MPFR", "Free Software Foundation, Inc.", "https://www.mpfr.org/"},
    {
        "NLopt",
        "2007-2014 Massachusetts Institute of Technology",
        "https://github.com/stevengj/nlopt",
    },
    {"oneTBB", "2005-2023 Intel Corporation", "https://github.com/oneapi-src/oneTBB"},
    {"OpenEXR", "Contributors to the OpenEXR Project", "https://openexr.com/"},
    {
        "OpenSSL",
        "1998-2026 The OpenSSL Project Authors; 1995-1998 Eric A. Young, Tim J. Hudson",
        "https://www.openssl.org/",
    },
    {"OpenVDB", "Contributors to the OpenVDB Project", "https://www.openvdb.org/"},
    {"pugixml", "2006-2025 Arseny Kapoulkine", "https://pugixml.org/"},
    {"QOI", "2021 Dominic Szablewski", "https://qoiformat.org/"},
    {"rapidyaml", "2018 Joao Paulo Magalhaes", "https://github.com/biojppm/rapidyaml"},
    {"SDL", "1997-2025 Sam Lantinga", "https://www.libsdl.org/"},
    {
        "sentry-native",
        "2019 Sentry and individual contributors",
        "https://github.com/getsentry/sentry-native",
    },
    {"sol2", "2013-2022 Rapptz, ThePhD, and contributors", "https://github.com/ThePhD/sol2"},
    {"spdlog", "2016 Gabi Melman", "https://github.com/gabime/spdlog"},
    {"stb_image", "2017 Sean Barrett", "https://github.com/nothings/stb"},
    {"tl::expected", "2017 Sy Brand", "https://github.com/TartanLlama/expected"},
    {
        "unordered_dense",
        "2022-2023 Martin Leitner-Ankerl",
        "https://github.com/martinus/unordered_dense",
    },
    {
        "WebView2 (Windows)",
        "Microsoft Corporation",
        "https://developer.microsoft.com/microsoft-edge/webview2/",
    },
    {"yaml-cpp", "2008-2015 Jesse Beder", "https://github.com/jbeder/yaml-cpp"},
    {"Yoga", "Facebook, Inc. and its affiliates", "https://github.com/facebook/yoga"},
    {"Z3", "Microsoft Corporation", "https://github.com/Z3Prover/z3"},
    {"zlib", "1995-2022 Jean-loup Gailly and Mark Adler", "https://zlib.net/"},
    {"Zstandard", "Meta Platforms, Inc. and affiliates", "https://github.com/facebook/zstd"},

    // Fonts
    {"Inter font", "The Inter Project Authors", "https://rsms.me/inter/"},
    {"Noto Sans font", "2015-2021 Google Inc.", "https://fonts.google.com/noto"},
    {"Noto Sans CJK font", "Adobe", "https://github.com/notofonts/noto-cjk"},
    {"Noto Sans Thai font", "Google Inc.", "https://fonts.google.com/noto"},
};

} // namespace Slic3r::App
