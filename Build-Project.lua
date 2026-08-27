workspace "RedLogic"
   architecture "x64"
   configurations { "Debug", "Release", "Dist" }
   startproject "RedLogic"

outputdir = "%{cfg.buildcfg}-%{cfg.system}-%{cfg.architecture}"

function ConfigureFirstPartyProject()
   language "C++"
   cppdialect "C++latest"
   staticruntime "off"
   warnings "Extra"
   externalwarnings "Off"

   filter "system:windows"
      systemversion "latest"
      buildoptions
      {
         "/EHsc",
         "/permissive-",
         "/Zc:preprocessor",
         "/Zc:__cplusplus",
         "/w14242",
         "/w14254",
         "/w14263",
         "/w14265",
         "/w14287",
         "/w14296",
         "/w14311",
         "/w14545",
         "/w14546",
         "/w14547",
         "/w14549",
         "/w14555",
         "/w14619",
         "/w14640",
         "/w14826",
         "/w14905",
         "/w14906",
         "/w14928"
      }
      defines { "WL_PLATFORM_WINDOWS" }

   filter "configurations:Debug"
      defines { "WL_DEBUG" }
      runtime "Debug"
      symbols "On"

   filter "configurations:Release"
      defines { "WL_RELEASE" }
      runtime "Release"
      optimize "On"
      symbols "On"

   filter "configurations:Dist"
      defines { "WL_DIST" }
      runtime "Release"
      optimize "On"
      symbols "Off"

   filter "files:**.cpp"
      externalwarnings "Off"

   filter {}
end

include "Build-External.lua"
include "RedLogicCore/Build-RedLogicCore.lua"
include "RedLogic/Build-RedLogic.lua"
include "RedLogicTests/Build-RedLogicTests.lua"
