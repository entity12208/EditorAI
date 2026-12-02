cmake_minimum_required(VERSION 3.21)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if ("${CMAKE_SYSTEM_NAME}" STREQUAL "iOS" OR IOS)
    set(CMAKE_OSX_ARCHITECTURES "arm64")
else()
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64")
endif()
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

project(EditorAI VERSION 2.2.0)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS src/*.cpp)
add_library(${PROJECT_NAME} SHARED ${SOURCES})

if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Unable to find Geode SDK! Please define GEODE_SDK environment variable to point to Geode")
else()
    message(STATUS "Found Geode: $ENV{GEODE_SDK}")
endif()

if (ANDROID)
    # Geode 6 requires NDK r29+ (arc uses std::atomic_ref). Its libc++ exposes a
    # missing <type_traits> include in the bundled nontype_functional
    # dependency. Force-include it for every TU; harmless otherwise.
    add_compile_options(-include type_traits)
endif()

add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)

# Desktop overlay. Touch platforms use the native Cocos studio and keyboard;
# no ImGui backend or desktop keyboard hooks are linked on iOS/Android.
if (WIN32 OR (APPLE AND NOT IOS AND NOT "${CMAKE_SYSTEM_NAME}" STREQUAL "iOS"))
    # IMGUI_VERSION is read by gd-imgui-cocos's own CMakeLists (its CPM
    # fetch of dear imgui) — not dead, despite no reference in this file.
    # Main-HEAD backend needs >= 1.89.5 (AddMouseSourceEvent).
    set(IMGUI_VERSION "v1.92.4")
    # Pinned to main HEAD: the 1.0.0 tag (Dec 2023) predates Geode 5.x APIs.
    CPMAddPackage("gh:matcool/gd-imgui-cocos#b93f08ccef778a53ebba09b20c347f6a63980119")

    # EditorAI never opens the upstream demo window; keep its examples out
    # of the shipped mod without changing the fetched dependency checkout.
    get_target_property(_editorai_imgui_sources imgui-cocos INTERFACE_SOURCES)
    list(FILTER _editorai_imgui_sources EXCLUDE REGEX "/imgui_demo\\.cpp$")
    set_property(TARGET imgui-cocos PROPERTY INTERFACE_SOURCES "${_editorai_imgui_sources}")

    target_link_libraries(${PROJECT_NAME} imgui-cocos)
    target_compile_definitions(${PROJECT_NAME} PRIVATE EDITORAI_HAS_IMGUI=1)
endif()

setup_geode_mod(${PROJECT_NAME})
