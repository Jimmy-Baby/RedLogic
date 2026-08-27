group "Tests"
project "RedLogicTests"
   kind "ConsoleApp"
   ConfigureFirstPartyProject()

   files
   {
      "src/**.h",
      "src/**.cpp"
   }

   includedirs
   {
      "./src",
      "../RedLogicCore/src"
   }

   links { "RedLogicCore" }

   targetdir ("../bin/" .. outputdir .. "/%{prj.name}")
   objdir ("../bin-int/" .. outputdir .. "/%{prj.name}")
group ""
