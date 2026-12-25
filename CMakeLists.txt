cmake_minimum_required(VERSION 3.21)
project(SimpleMarkdownEditor C CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
add_compile_options(/utf-8 /MP /Gy /Gw)
add_link_options(/OPT:REF /OPT:ICF)

# The two libraries, built into the program.
set(SCI ${CMAKE_SOURCE_DIR}/third_party/scintilla)
file(GLOB SCI_SOURCES ${SCI}/src/*.cxx ${SCI}/win32/*.cxx)
list(FILTER SCI_SOURCES EXCLUDE REGEX "ScintillaDLL")
add_library(scintilla STATIC ${SCI_SOURCES})
target_include_directories(scintilla PRIVATE ${SCI}/src ${SCI}/win32 PUBLIC ${SCI}/include)
target_compile_options(scintilla PRIVATE /EHsc /W0)
add_library(md4c STATIC third_party/md4c/md4c.c third_party/md4c/entity.c)
target_include_directories(md4c PUBLIC third_party/md4c)
target_compile_options(md4c PRIVATE /W0)

# Everything that needs no window, so that the tests can use it as it is.
add_library(core STATIC src/document.cpp src/markdown.cpp src/search.cpp src/highlight.cpp src/settings.cpp src/keys.cpp
  src/format.cpp src/code.cpp)
target_include_directories(core PUBLIC src)
target_link_libraries(core PUBLIC md4c)
target_compile_options(core PRIVATE /W4 /permissive- /EHsc)

add_executable(SimpleMarkdownEditor WIN32 src/main.cpp src/editor.cpp src/preview.cpp src/fonts.cpp src/features_window.cpp src/headings_panel.cpp src/tip.cpp src/app.rc src/app.manifest)
target_compile_options(SimpleMarkdownEditor PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4 /permissive- /EHsc>)
target_link_libraries(SimpleMarkdownEditor PRIVATE core scintilla user32 gdi32 shell32 ole32 oleaut32 imm32 dwrite dwmapi uxtheme
  comdlg32 comctl32 windowscodecs advapi32 delayimp)
# Loaded only when they are first used, which for most of them is never.
foreach(dll comdlg32 comctl32 ole32 oleaut32 shell32 imm32 uxtheme)
  target_link_options(SimpleMarkdownEditor PRIVATE /DELAYLOAD:${dll}.dll)
endforeach()

# The font lies beside the program, for where Windows does not have it.
file(GLOB FONTS ${CMAKE_SOURCE_DIR}/third_party/fonts/*)
add_custom_command(TARGET SimpleMarkdownEditor POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:SimpleMarkdownEditor>/fonts
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${FONTS} $<TARGET_FILE_DIR:SimpleMarkdownEditor>/fonts/)

add_executable(core_test tests/core_test.cpp)
target_link_libraries(core_test PRIVATE core)
target_compile_options(core_test PRIVATE /EHsc)

install(TARGETS SimpleMarkdownEditor RUNTIME DESTINATION .)
install(FILES LICENSE DESTINATION .)
install(FILES third_party/scintilla/License.txt DESTINATION . RENAME LICENSE-Scintilla.txt)
install(FILES third_party/md4c/LICENSE.md DESTINATION . RENAME LICENSE-md4c.txt)
install(FILES ${FONTS} DESTINATION fonts)
