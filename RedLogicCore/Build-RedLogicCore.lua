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

   targetdir ("../bin/" .. outputdir .. "/%{prj.name}")
   objdir ("../bin-int/" .. outputdir .. "/%{prj.name}")
group ""
