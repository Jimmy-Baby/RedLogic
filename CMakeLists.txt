cmake_minimum_required(VERSION 3.25)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
    message(FATAL_ERROR "Use cmake --preset vs2022 to generate the project in build/.")
endif()

set(CMAKE_CONFIGURATION_TYPES "Debug;Release;Dist" CACHE STRING "RedLogic configurations")
project(RedLogic LANGUAGES CXX)

if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "RedLogic requires Windows x64 and MSVC.")
endif()

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendor/imgui/imgui.cpp" OR
   NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendor/glaze/include/glaze/glaze.hpp")
    message(FATAL_ERROR "Initialize dependencies with git submodule update --init --recursive")
endif()

set(CMAKE_CXX_FLAGS_DIST "${CMAKE_CXX_FLAGS_RELEASE}")
set(CMAKE_EXE_LINKER_FLAGS_DIST "${CMAKE_EXE_LINKER_FLAGS_RELEASE}")
set_property(GLOBAL PROPERTY USE_FOLDERS ON)
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT RedLogic)

function(configure_redlogic target)
    target_compile_definitions(${target} PRIVATE WL_PLATFORM_WINDOWS WL_$<UPPER_CASE:$<CONFIG>>)
    target_compile_options(${target} PRIVATE
        /std:c++latest /permissive- /Zc:preprocessor /Zc:__cplusplus /W4 /external:W0
        /w14242 /w14254 /w14263 /w14265 /w14287 /w14296 /w14311 /w14545 /w14546
        /w14547 /w14549 /w14555 /w14619 /w14640 /w14826 /w14905 /w14906 /w14928
        $<$<CONFIG:Release>:/Zi>
    )
    if(CMAKE_GENERATOR MATCHES "Visual Studio")
        target_compile_options(${target} PRIVATE /MP)
    endif()
endfunction()

set(sdl_dir "${CMAKE_CURRENT_SOURCE_DIR}/vendor/SDL2")
add_library(SDL2 SHARED IMPORTED)
set_target_properties(SDL2 PROPERTIES
    IMPORTED_LOCATION "${sdl_dir}/lib/x64/SDL2.dll"
    IMPORTED_IMPLIB "${sdl_dir}/lib/x64/SDL2.lib"
    INTERFACE_INCLUDE_DIRECTORIES "${sdl_dir}/include"
)

add_library(imgui STATIC
    vendor/imgui/imgui.cpp
    vendor/imgui/imgui_draw.cpp
    vendor/imgui/imgui_tables.cpp
    vendor/imgui/imgui_widgets.cpp
    vendor/imgui/backends/imgui_impl_sdl2.cpp
    vendor/imgui/backends/imgui_impl_opengl3.cpp
    vendor/imgui/misc/cpp/imgui_stdlib.cpp
)
target_include_directories(imgui SYSTEM PUBLIC vendor/imgui)
target_link_libraries(imgui PRIVATE SDL2)
target_compile_options(imgui PRIVATE /W0)

add_library(ImNodes STATIC
    RedLogic/src/ImNodes/ImNodes.cpp
    RedLogic/src/ImNodes/ImNodes.h
    RedLogic/src/ImNodes/ImNodesInternal.h
)
target_include_directories(ImNodes SYSTEM PUBLIC RedLogic/src/ImNodes)
target_link_libraries(ImNodes PUBLIC imgui)
target_compile_options(ImNodes PRIVATE /W0)
set_target_properties(imgui ImNodes PROPERTIES FOLDER Dependencies)

file(GLOB_RECURSE core_sources CONFIGURE_DEPENDS RedLogicCore/src/*.cpp RedLogicCore/src/*.h)
add_library(RedLogicCore STATIC ${core_sources})
configure_redlogic(RedLogicCore)
target_include_directories(RedLogicCore PUBLIC RedLogicCore/src)
target_include_directories(RedLogicCore SYSTEM PRIVATE vendor/glaze/include)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/RedLogicCore/src" FILES ${core_sources})

file(GLOB_RECURSE editor_sources CONFIGURE_DEPENDS
    RedLogic/src/Editor/*.cpp RedLogic/src/Editor/*.h
    RedLogic/src/Platform/*.cpp RedLogic/src/Platform/*.h
)
add_executable(RedLogic RedLogic/src/RedLogic.cpp ${editor_sources})
configure_redlogic(RedLogic)
target_include_directories(RedLogic PRIVATE RedLogic/src)
target_link_libraries(RedLogic PRIVATE RedLogicCore ImNodes SDL2 opengl32 ole32 shell32)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/RedLogic/src" FILES ${editor_sources})

# Dist uses the Windows subsystem with the same main() as the console builds.
set_property(TARGET RedLogic PROPERTY WIN32_EXECUTABLE $<CONFIG:Dist>)
target_link_options(RedLogic PRIVATE $<$<CONFIG:Dist>:/ENTRY:mainCRTStartup>)
add_custom_command(TARGET RedLogic POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:SDL2>" "$<TARGET_FILE_DIR:RedLogic>"
    VERBATIM
)

file(GLOB_RECURSE test_sources CONFIGURE_DEPENDS RedLogicTests/src/*.cpp RedLogicTests/src/*.h)
add_executable(RedLogicTests ${test_sources}
    RedLogic/src/Editor/BusRoutingTransition.cpp
    RedLogic/src/Editor/EditorDocumentFactory.cpp
    RedLogic/src/Editor/EditorCommandHistory.cpp
    RedLogic/src/Editor/EditorIdRegistry.cpp
    RedLogic/src/Editor/ModuleNavigationHistory.cpp
    RedLogic/src/Editor/ModuleComponentDefinition.cpp
    RedLogic/src/Editor/ModuleLibraryCollection.cpp
    RedLogic/src/Editor/RecentProjects.cpp
    RedLogic/src/Editor/SimulationPlayback.cpp
    RedLogic/src/Editor/SimulationUpdates.cpp
)
configure_redlogic(RedLogicTests)
target_include_directories(RedLogicTests PRIVATE RedLogicTests/src RedLogic/src)
target_link_libraries(RedLogicTests PRIVATE RedLogicCore)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/RedLogicTests/src" FILES ${test_sources})

foreach(target RedLogic RedLogicTests)
    target_link_options(${target} PRIVATE $<$<CONFIG:Release>:/DEBUG:FULL>)
endforeach()

enable_testing()
# The persistence tests resolve RedLogicTests/Fixtures relative to the repository root.
set_property(TARGET RedLogicTests PROPERTY VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME RedLogicTests COMMAND RedLogicTests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
