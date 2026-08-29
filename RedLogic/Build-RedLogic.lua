group "Applications"
project "RedLogic"
   kind "ConsoleApp"
   ConfigureFirstPartyProject()

   files
   {
      "src/RedLogic.cpp",
      "src/Editor/**.h",
      "src/Editor/**.cpp",
      "src/Platform/**.h",
      "src/Platform/**.cpp"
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
      "Opengl32.lib",
      "Ole32.lib",
      "Shell32.lib"
   }

   targetdir ("../bin/" .. outputdir .. "/%{prj.name}")
   objdir ("../bin-int/" .. outputdir .. "/%{prj.name}")

   postbuildcommands
   {
      '{COPYFILE} "../vendor/SDL2/lib/x64/SDL2.dll" "%{cfg.targetdir}/SDL2.dll"'
   }

   filter "configurations:Dist"
      kind "WindowedApp"

   filter {}
group ""
