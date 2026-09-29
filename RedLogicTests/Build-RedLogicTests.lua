group "Tests"
project "RedLogicTests"
   kind "ConsoleApp"
   ConfigureFirstPartyProject()

   files
   {
      "src/**.h",
      "src/**.cpp",
      "../RedLogic/src/Editor/BusRoutingTransition.cpp",
      "../RedLogic/src/Editor/BusRoutingTransition.h",
      "../RedLogic/src/Editor/EditorDocumentFactory.cpp",
      "../RedLogic/src/Editor/EditorDocumentFactory.h",
      "../RedLogic/src/Editor/EditorCommandHistory.cpp",
      "../RedLogic/src/Editor/EditorCommandHistory.h",
      "../RedLogic/src/Editor/EditorIdRegistry.cpp",
      "../RedLogic/src/Editor/EditorIdRegistry.h",
      "../RedLogic/src/Editor/ModuleNavigationHistory.cpp",
      "../RedLogic/src/Editor/ModuleNavigationHistory.h",
      "../RedLogic/src/Editor/ModuleComponentDefinition.cpp",
      "../RedLogic/src/Editor/ModuleComponentDefinition.h",
      "../RedLogic/src/Editor/ModuleLibraryCollection.cpp",
      "../RedLogic/src/Editor/ModuleLibraryCollection.h",
      "../RedLogic/src/Editor/RecentProjects.cpp",
      "../RedLogic/src/Editor/RecentProjects.h",
      "../RedLogic/src/Editor/SimulationPlayback.cpp",
      "../RedLogic/src/Editor/SimulationPlayback.h"
   }

   includedirs
   {
      "./src",
      "../RedLogic/src",
      "../RedLogicCore/src"
   }

   links { "RedLogicCore" }

   targetdir ("../bin/" .. outputdir .. "/%{prj.name}")
   objdir ("../bin-int/" .. outputdir .. "/%{prj.name}")
group ""
