project "imgui"
	location "projects/imgui"
	kind "StaticLib"
	language "C++"
	cppdialect "C++11"
	warnings "Off"
    staticruntime "off"
	targetdir ("../bin/" .. outputdir .. "/%{prj.name}")
	objdir ("../bin-int/" .. outputdir .. "/%{prj.name}")

	files -- Files paths are relative to the PROJECT files path. The same goes for include dirs, and the output directories above.
	{
		"./imgui/imconfig.h",
		"./imgui/imgui.h",
		"./imgui/imgui.cpp",
		"./imgui/imgui_draw.cpp",
		"./imgui/imgui_internal.h",
		"./imgui/imgui_tables.cpp",
		"./imgui/imgui_widgets.cpp",
		"./imgui/imstb_rectpack.h",
		"./imgui/imstb_textedit.h",
		"./imgui/imstb_truetype.h",
		"./imgui/backends/imgui_impl_sdl2.cpp",
		"./imgui/backends/imgui_impl_sdl2.h",
		"./imgui/backends/imgui_impl_opengl3.cpp",
		"./imgui/backends/imgui_impl_opengl3.h",
		"./imgui/misc/cpp/imgui_stdlib.cpp",
		"./imgui/misc/cpp/imgui_stdlib.h"
	}
	
	includedirs
	{
		"./SDL2/include",
		"./imgui/",
    }

	filter "configurations:Debug"
		runtime "Debug"
		symbols "On"

	filter "configurations:Release or Dist"
		runtime "Release"
		optimize "On"

	filter {}
