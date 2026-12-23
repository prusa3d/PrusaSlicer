#pragma once

#include "Slic3r/App/Lua/Plugin.hpp"
#include "Slic3r/Biz/Lua/LuaEngine.hpp"

#include <string>

/** @brief Parses a plugin whose `info.params` table has the given entries, written in Lua. */
inline Slic3r::App::Lua::Plugin::ParseResult parse_plugin(const std::string& params, const std::string& type = "project.plugin")
{
    Slic3r::Biz::Lua::LuaEngine lua;
    lua.run_script(
        "info = {id = 'p', type = '" + type + "', params = {"
        + params
        + "}}\nfunction execute(opts) end"
    );
    return Slic3r::App::Lua::Plugin::parse(lua, "bundle", "test.lua");
}
