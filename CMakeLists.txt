cmake_minimum_required(VERSION 3.20)
project(PokoType VERSION 1.0.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_executable(poko WIN32
    src/main.cpp
    src/app.h
    src/audio.cpp
    src/audio.h
    src/config.cpp
    src/config.h
    src/focus.cpp
    src/focus.h
    src/ogg.cpp
    src/settings.cpp
    src/settings.h
    src/sounds.cpp
    src/sounds.h
    src/ui.cpp
    src/ui.h
    res/poko.rc
    res/resource.h
    res/poko.exe.manifest
)

target_include_directories(poko PRIVATE src res "${CMAKE_CURRENT_BINARY_DIR}")

file(GLOB_RECURSE POKO_SOUND_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/sounds/*.wav")
set(POKO_SOUNDS_RC "")
foreach(wav IN LISTS POKO_SOUND_FILES)
    file(RELATIVE_PATH rel "${CMAKE_CURRENT_SOURCE_DIR}/res/sounds" "${wav}")
    string(REGEX REPLACE "\\.[Ww][Aa][Vv]$" "" id "${rel}")
    string(REGEX REPLACE "[^A-Za-z0-9]" "_" id "${id}")
    string(TOUPPER "${id}" id)
    string(APPEND POKO_SOUNDS_RC "${id} WAVE \"${wav}\"\n")
endforeach()
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/sounds.rc" CONTENT "${POKO_SOUNDS_RC}" @ONLY)
set_source_files_properties(res/poko.rc PROPERTIES OBJECT_DEPENDS "${POKO_SOUND_FILES}")

add_executable(gen_sounds EXCLUDE_FROM_ALL tools/gen_sounds.cpp)

target_compile_definitions(poko PRIVATE
    UNICODE _UNICODE
    WIN32_LEAN_AND_MEAN NOMINMAX
    _WIN32_WINNT=0x0A00
)

target_link_libraries(poko PRIVATE
    comctl32 comdlg32 shell32 ole32 uuid advapi32
    avrt dwmapi gdiplus
    mfplat mfreadwrite mfuuid
)

if(MSVC)
    target_compile_options(poko PRIVATE /W4 /permissive- /utf-8 /GR-)
    target_link_libraries(poko PRIVATE delayimp)
    target_link_options(poko PRIVATE
        /DELAYLOAD:mfplat.dll
        /DELAYLOAD:mfreadwrite.dll
        /DELAYLOAD:gdiplus.dll
        $<$<NOT:$<CONFIG:Debug>>:/OPT:REF>
        $<$<NOT:$<CONFIG:Debug>>:/OPT:ICF>
    )
endif()
