group "Applications"
project "RedLogic"
   kind "ConsoleApp"
   ConfigureFirstPartyProject()

   files
   {
      "src/RedLogic.cpp",
      "src/NodeEditor/**.h",
      "src/NodeEditor/**.cpp"
   }

   includedirs
   {
      "./src",
      "../RedLogicCore/src"
   }

   externalincludedirs
   {
      "./src/ImNodes",
      "../vendor/imgui",
      "../vendor/SDL2/include"
   }

   links
   {
      "RedLogicCore",
      "imgui",
      "ImNodes",
      "../vendor/SDL2/lib/x64/SDL2.lib",
      "Opengl32.lib"
   }

   targetdir ("../bin/" .. outputdir .. "/%{prj.name}")
   objdir ("../bin-int/" .. outputdir .. "/%{prj.name}")

   filter "configurations:Dist"
      kind "WindowedApp"

   filter {}
group ""
