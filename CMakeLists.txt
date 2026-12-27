cmake_minimum_required(VERSION 3.20)
project(vis_c64demo VERSION 1.5.0 LANGUAGES C RC)

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR
    "Winamp 2 needs a 32-bit MSVC build. Delete the build folder and run: "
    "cmake -S . -B build -A Win32")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# Static runtime, so no redistributable DLLs are needed.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# The host looks for the plugin in its own folder: build/bin/<config>.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# C5105: winbase.h in SDK 10.0.19041 triggers it in C11 mode.
add_compile_options($<$<COMPILE_LANGUAGE:C>:/W4> $<$<COMPILE_LANGUAGE:C>:/WX>
                    $<$<COMPILE_LANGUAGE:C>:/wd5105>)
add_compile_definitions(WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS
                        PLUGIN_VERSION="${PROJECT_VERSION}"
                        PLUGIN_MAJOR=${PROJECT_VERSION_MAJOR}
                        PLUGIN_MINOR=${PROJECT_VERSION_MINOR}
                        PLUGIN_PATCH=${PROJECT_VERSION_PATCH})
include_directories(sdk src)

# Everything that draws. Shared by the plugin and effect_test.
set(DEMO_SOURCES
    src/audio.h src/beatclock.h
    src/demo.c src/demo.h src/director.c src/director.h src/fb.c src/fb.h src/flashguard.c
    src/flashguard.h src/font.c src/font.h src/shifter.c src/shifter.h
    src/sprite.c src/sprite.h src/title.c src/title.h src/transition.c
    src/transition.h src/winamp_ipc.h
    src/effects/effect.h src/effects/scroller.h src/effects/screens.c src/effects/screens.h
    src/effects/solid.c src/effects/space.c src/effects/space.h src/effects/vector.h
    src/effects/field.c src/effects/field.h src/effects/sky.c src/effects/sky.h
    src/effects/big.c src/effects/border.c src/effects/chain.c src/effects/chars.c src/effects/city.c src/effects/dots.c src/effects/dycp.c src/effects/fire.c src/effects/floor.c
    src/effects/glow.c src/effects/kaleido.c src/effects/kefrens.c src/effects/knot.c src/effects/landscape.c src/effects/moire.c src/effects/rotozoom.c
    src/effects/tunnel.c
    src/effects/plasma.c src/effects/raster.c src/effects/sphere.c
    src/effects/twister.c src/effects/vector.c src/effects/wormhole.c
    src/effects/disco.c src/effects/disco.h src/effects/dancer.c src/effects/dancer.h
    src/effects/fireworks.c src/effects/fireworks.h src/effects/maze.c src/effects/maze.h
    src/effects/scope.c src/effects/scroller.c src/effects/starfield.c)

add_library(vis_c64demo MODULE src/plugin.c src/vis_api.h
            src/audio.c src/audio.h src/beatclock.c src/beatclock.h src/overlay.c src/overlay.h
            src/recorder.c src/recorder.h src/recording.h
            src/settings.c src/settings.h src/dialog.c src/dialog.h
            src/plugin.rc src/resource.h ${DEMO_SOURCES})
target_link_libraries(vis_c64demo PRIVATE user32 gdi32 winmm)

add_executable(host host/host.c host/sandbox.c host/sandbox.h host/image.c host/image.h host/source.c host/source.h
               src/fb.c src/fb.h src/vis_api.h)
target_link_libraries(host PRIVATE user32 gdi32)

add_executable(config_test host/config_test.c host/sandbox.c host/sandbox.h
               host/image.c host/image.h host/source.c host/source.h
               src/vis_api.h src/resource.h)
target_link_libraries(config_test PRIVATE user32 gdi32)

add_executable(fb_test host/fb_test.c host/image.c host/image.h src/fb.c src/fb.h)

add_executable(audio_test host/audio_test.c host/source.c host/source.h
               src/audio.c src/audio.h src/beatclock.c src/beatclock.h src/recording.h)

add_executable(effect_test host/effect_test.c host/image.c host/image.h
               src/audio.h ${DEMO_SOURCES})
target_link_libraries(effect_test PRIVATE user32)

add_executable(demo_test host/demo_test.c host/image.c host/image.h
               host/source.c host/source.h src/audio.c src/beatclock.c ${DEMO_SOURCES})
target_link_libraries(demo_test PRIVATE user32)
