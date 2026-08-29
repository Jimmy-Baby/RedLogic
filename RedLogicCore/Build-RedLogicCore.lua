group "Core"
project "RedLogicCore"
   kind "StaticLib"
   ConfigureFirstPartyProject()

   files
   {
      "src/**.h",
      "src/**.cpp"
   }

   includedirs { "./src" }

   externalincludedirs { "../vendor/glaze/include" }

   targetdir ("../bin/" .. outputdir .. "/%{prj.name}")
   objdir ("../bin-int/" .. outputdir .. "/%{prj.name}")
group ""
