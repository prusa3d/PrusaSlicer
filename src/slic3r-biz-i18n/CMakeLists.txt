add_library(slic3r-biz-i18n STATIC
    include/Slic3r/Biz/I18N.hpp
    src/Slic3r/Biz/I18N.cpp
)

target_include_directories(slic3r-biz-i18n PUBLIC include)
target_link_libraries(slic3r-biz-i18n PRIVATE Boost::locale)
