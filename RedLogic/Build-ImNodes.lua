project "ImNodes"
   location "projects/ImNodes"
   kind "StaticLib"
   language "C++"
   cppdialect "C++11"
   staticruntime "off"
   warnings "Off"

   files
   {
      "src/ImNodes/ImNodes.h",
      "src/ImNodes/ImNodesInternal.h",
      "src/ImNodes/ImNodes.cpp"
   }

   externalincludedirs { "../vendor/imgui" }
   links { "imgui" }

   targetdir ("../bin/" .. outputdir .. "/%{prj.name}")
   objdir ("../bin-int/" .. outputdir .. "/%{prj.name}")

   filter "configurations:Debug"
      runtime "Debug"
      symbols "On"

   filter "configurations:Release or Dist"
      runtime "Release"
      optimize "On"

   filter {}
