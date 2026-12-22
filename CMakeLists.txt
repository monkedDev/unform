cmake_minimum_required(VERSION 3.24)
project(unform VERSION 0.2.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets OpenGL OpenGLWidgets Svg Concurrent)
find_package(OpenGL REQUIRED)

add_library(unform_model STATIC
    src/Core/Math.hpp src/Document/Document.hpp src/Scene/Scene.hpp src/Scene/Scene.cpp src/Scene/Typography.cpp
    src/Emoji/Graphic.hpp src/Emoji/Graphic.cpp src/Emoji/Catalog.hpp src/Emoji/Catalog.cpp
    src/Modifiers/Modifiers.hpp src/Modifiers/Modifiers.cpp
    src/Geometry/Geometry.hpp src/Geometry/Geometry.cpp src/Geometry/Paths.hpp src/Geometry/Paths.cpp
    src/Serialization/Project.hpp src/Serialization/Project.cpp
    src/Commands/Editor.hpp src/Commands/Editor.cpp src/Commands/Structure.cpp)
target_include_directories(unform_model PUBLIC src)
target_compile_definitions(unform_model PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(unform_model PUBLIC Qt6::Gui PRIVATE OpenGL::GLU Qt6::Svg)

add_library(unform_graphics STATIC
    src/Renderer/Renderer.hpp src/Renderer/Renderer.cpp
    src/Effects/Framebuffer.hpp src/Effects/Framebuffer.cpp)
target_link_libraries(unform_graphics PUBLIC unform_model Qt6::OpenGL)

add_library(unform_ui STATIC
    src/UI/MainWindow.hpp src/UI/MainWindow.cpp src/UI/Inspector.cpp src/UI/Workflows.cpp
    src/UI/EmojiPalette.hpp src/UI/EmojiPalette.cpp src/UI/EmojiWorkflow.cpp
    src/UI/Canvas.hpp src/UI/Canvas.cpp src/UI/Theme.hpp
    src/Tools/Interaction.hpp src/Tools/Interaction.cpp src/Tools/DetailTools.hpp src/Tools/DetailTools.cpp src/Document/Sample.cpp)
target_link_libraries(unform_ui PUBLIC unform_graphics Qt6::Widgets Qt6::OpenGLWidgets PRIVATE Qt6::Concurrent)
qt_add_executable(unform WIN32 src/main.cpp)
target_link_libraries(unform PRIVATE unform_ui)
target_compile_definitions(unform PRIVATE UNFORM_VERSION="${PROJECT_VERSION}")

if(MSVC)
    foreach(target unform_model unform_graphics unform_ui unform)
        target_compile_options(${target} PRIVATE /utf-8 /W4)
    endforeach()
else()
    foreach(target unform_model unform_graphics unform_ui unform)
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endforeach()
endif()

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    qt_add_executable(unform_tests tests/ModelTests.cpp)
    target_link_libraries(unform_tests PRIVATE unform_model Qt6::Test)
    add_test(NAME model COMMAND unform_tests)
    qt_add_executable(unform_editor_tests tests/EditorTests.cpp)
    target_link_libraries(unform_editor_tests PRIVATE unform_ui Qt6::Test)
    add_test(NAME editor COMMAND unform_editor_tests)
    add_test(NAME editor_hidpi COMMAND unform_editor_tests)
    set_tests_properties(editor_hidpi PROPERTIES ENVIRONMENT "QT_SCALE_FACTOR=1.5")
    set_tests_properties(editor editor_hidpi PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE)
endif()

install(TARGETS unform RUNTIME DESTINATION .)
set(emoji_files catalog.json CREDITS.md unicode-license.txt)
foreach(asset IN LISTS emoji_files)
    configure_file("assets/emoji/${asset}" "emoji/${asset}" COPYONLY)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/emoji/${asset}" DESTINATION emoji)
endforeach()
if(WIN32 AND MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    get_filename_component(compiler_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
    foreach(dll libc++.dll libunwind.dll)
        if(NOT EXISTS "${compiler_bin}/${dll}")
            message(FATAL_ERROR "LLVM-MinGW runtime is missing: ${compiler_bin}/${dll}")
        endif()
        install(FILES "${compiler_bin}/${dll}" DESTINATION .)
    endforeach()
endif()
install(CODE [[set(QT_DEPLOY_BIN_DIR ".")]])
qt_generate_deploy_app_script(TARGET unform OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR NO_TRANSLATIONS)
install(SCRIPT "${deploy_script}")
