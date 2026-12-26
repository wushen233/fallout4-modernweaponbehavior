set_xmakever("3.0.0")

set_config("commonlib_ini", true)
set_config("commonlib_json", true)
set_config("commonlib_xbyak", true)

local commonlibf4_path = os.getenv("COMMONLIBF4_PATH")
local commonlibf4_profile = os.getenv("COMMONLIBF4_PROFILE")
if commonlibf4_path and commonlibf4_path ~= "" then
    includes(commonlibf4_path)
    if commonlibf4_profile and commonlibf4_profile ~= "" then
        print("[commonlibf4] profile=" .. commonlibf4_profile)
    end
else
    includes("lib/commonlibf4")
end

set_project("Modern Weapon Behavior")
set_version("3.3.0")
set_license("GPL-3.0")
set_languages("c++23")
set_warnings("allextra")

add_rules("mode.debug", "mode.releasedbg")
add_rules("plugin.vsxmake.autoupdate")

add_defines("COMMONLIB_RUNTIMECOUNT=3")

local fusion = os.getenv("FUSIONFRAMEWORK_DIR") or "lib/FusionFramework"
add_requires("nlohmann_json", "toml11 v4.4.0")
add_requires("imgui v1.92.7", { configs = { dx11 = true } })

target("MWB")
    add_includedirs(path.join(fusion, "include"))
    add_linkdirs(os.getenv("FUSIONFRAMEWORK_LIBDIR") or path.join(fusion, "build/windows/x64/releasedbg"))
    add_packages("nlohmann_json", "toml11")
    add_cxxflags("/utf-8", { force = true })
    add_packages("imgui", { links = {} })
    add_links("FusionFramework")
    add_shflags("/DELAYLOAD:FusionFramework.dll", { force = true })
    add_syslinks("delayimp", "shell32", "user32", "xinput9_1_0")
    add_rules("commonlibf4.plugin", {
        name = "Modern Weapon Behavior",
        author = "LuBuCake @ 2026",
        description = "All-in-one overhaul of Fallout 4's weapon behaviors, including first and third person.",
    })

    set_symbols("debug")

    add_files("src/**.cpp")
    add_headerfiles("src/**.h", "src/**.inl")
    add_includedirs("src")
    set_pcxxheader("src/pch.h")
