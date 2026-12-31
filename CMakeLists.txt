cmake_minimum_required(VERSION 3.16)
project(degraded LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
option(DG_BUILD_CLI "Build the offline renderer with PNG support" ON)
option(DG_VIDEO_STUDY "Build the clip analysis and PAL title experiments" OFF)
option(DG_REFERENCE_TESTS "Run signal and media reference tests with NumPy and Pillow" OFF)
option(DG_SANITIZE "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    add_compile_options(-Wall -Wextra -Wpedantic)
    if(DG_SANITIZE)
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address,undefined)
    endif()
elseif(DG_SANITIZE)
    message(FATAL_ERROR "DG_SANITIZE requires GCC or Clang")
endif()

add_library(degraded_core STATIC src/frontend.c src/patch.c src/pal_channel.c src/bridge.c src/timebase.c src/signal.c src/pal.c src/pal625.c src/pal_pll.c src/display.c src/crt.c src/xy.c
    src/vhs.c src/vhs_detector.c src/vhs_record.c src/vhs_edit.c src/vhs_image.c
    src/tape.c src/head.c src/magnetic.c src/cassette.c src/audio.c src/scan.c src/copier.c src/nipkow.c)
target_include_directories(degraded_core PUBLIC include)
if(NOT MSVC)
    target_link_libraries(degraded_core PUBLIC m)
endif()

if(DG_BUILD_CLI)
    find_package(PNG 1.6 REQUIRED)
    add_executable(degraded app/main.c app/raster.c app/samples.c app/source.c app/video.c app/lens.c app/scope.c app/display.c)
    target_include_directories(degraded PRIVATE src)
    target_link_libraries(degraded PRIVATE degraded_core PNG::PNG)
    add_executable(degraded_monitor app/monitor.c app/feedback.c app/raster.c)
    target_link_libraries(degraded_monitor PRIVATE degraded_core)
    add_executable(degraded_tape app/tape.c app/samples.c)
    target_link_libraries(degraded_tape PRIVATE degraded_core)
    add_executable(diode_study experiments/scan/diode.c app/samples.c)
    target_include_directories(diode_study PRIVATE app)
    target_link_libraries(diode_study PRIVATE degraded_core)
    add_executable(degraded_scan app/scan.c app/samples.c)
    target_link_libraries(degraded_scan PRIVATE degraded_core)
    add_executable(degraded_copier app/copier.c app/samples.c)
    target_link_libraries(degraded_copier PRIVATE degraded_core)
    add_executable(degraded_nipkow app/nipkow.c app/samples.c)
    target_link_libraries(degraded_nipkow PRIVATE degraded_core)
    add_executable(degraded_xy app/xy.c app/samples.c)
    target_link_libraries(degraded_xy PRIVATE degraded_core)
    add_dependencies(degraded degraded_monitor degraded_tape degraded_scan degraded_copier degraded_nipkow degraded_xy diode_study)
endif()

if(DG_VIDEO_STUDY)
    add_executable(measure experiments/video-study/measure.c)
    add_executable(spot experiments/video-study/spot.c)
    add_executable(title experiments/video-study/title.c)
    target_link_libraries(title PRIVATE degraded_core)
    if(NOT MSVC)
        target_link_libraries(spot PRIVATE m)
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    foreach(name frontend patch bridge clock signal pal fields display tape head magnetic audio vhs_surface rf scan copier nipkow xy)
        add_executable(test_${name} tests/${name}.c)
        target_link_libraries(test_${name} PRIVATE degraded_core)
        add_test(NAME ${name} COMMAND test_${name})
    endforeach()
    target_include_directories(test_frontend PRIVATE src)
    target_include_directories(test_patch PRIVATE src)
    target_include_directories(test_bridge PRIVATE src)
    target_include_directories(test_clock PRIVATE src)
    if(DG_BUILD_CLI)
        add_executable(test_feedback tests/feedback.c app/feedback.c)
        target_include_directories(test_feedback PRIVATE app)
        target_link_libraries(test_feedback PRIVATE degraded_core)
        add_test(NAME feedback COMMAND test_feedback)
        add_executable(test_lens tests/lens.c app/lens.c)
        target_include_directories(test_lens PRIVATE app)
        target_link_libraries(test_lens PRIVATE degraded_core)
        add_test(NAME lens COMMAND test_lens)
        add_test(NAME render COMMAND degraded --out smoke --block 31 --loaded --drop-burst 48 12)
    endif()
    if(DG_REFERENCE_TESTS)
        if(NOT DG_BUILD_CLI)
            message(FATAL_ERROR "DG_REFERENCE_TESTS needs the CLI")
        endif()
        if(NOT DEFINED Python3_FIND_STRATEGY AND NOT DEFINED ENV{VIRTUAL_ENV})
            set(Python3_FIND_STRATEGY VERSION)
        endif()
        find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
        execute_process(COMMAND "${Python3_EXECUTABLE}" -c "import numpy, PIL.Image"
            RESULT_VARIABLE missing_packages ERROR_QUIET)
        if(NOT missing_packages EQUAL 0)
            message(FATAL_ERROR "PAL reference tests need NumPy and Pillow in ${Python3_EXECUTABLE}. "
                "Install experiments/pal/requirements.txt or set -DPython3_EXECUTABLE=/path/to/python.")
        endif()
        add_test(NAME colour_reference COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/colour.py $<TARGET_FILE:degraded>)
        add_test(NAME sync_reference COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/sync.py $<TARGET_FILE:degraded>)
        add_test(NAME frontend_reference COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/frontend.py $<TARGET_FILE:degraded>)
        add_test(NAME bridge_reference COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/bridge.py $<TARGET_FILE:test_bridge> $<TARGET_FILE:degraded>)
        add_test(NAME clock_reference COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/clock.py $<TARGET_FILE:test_clock> $<TARGET_FILE:degraded>)
        add_test(NAME xy_reference COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/experiments/xy/check.py $<TARGET_FILE:degraded_xy>)
        add_test(NAME nipkow_reference COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/experiments/nipkow/check.py $<TARGET_FILE:degraded_nipkow>)
        add_test(NAME copier_reference COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/experiments/copier/check.py $<TARGET_FILE:degraded_copier>)
        add_test(NAME scan_reference COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/experiments/scan/study.py $<TARGET_FILE:degraded_scan>
            $<TARGET_FILE:degraded_tape> --check)
        add_executable(scan_median app/scan.c app/samples.c src/scan.c)
        target_compile_definitions(scan_median PRIVATE DG_STUDY_MEDIAN)
        target_include_directories(scan_median PRIVATE include)
        if(NOT MSVC)
            target_link_libraries(scan_median PRIVATE m)
        endif()
        add_test(NAME pedal_reference COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/experiments/scan/pedals.py $<TARGET_FILE:degraded_scan>
            $<TARGET_FILE:diode_study> $<TARGET_FILE:scan_median> --check)
        add_test(NAME tape_reference COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/experiments/tape/study.py $<TARGET_FILE:degraded_tape> --check)
        add_test(NAME head_reference COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/experiments/tape/heads.py $<TARGET_FILE:degraded_tape> --check)
        add_test(NAME cassette_image COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/cassette.py $<TARGET_FILE:degraded_tape>)
        add_test(NAME audio_reference COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/experiments/tape/noise.py $<TARGET_FILE:degraded_tape> --check)
        add_test(NAME magnetic_reference COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/experiments/tape/magnetic.py $<TARGET_FILE:degraded_tape> --check)
        add_test(NAME pal_reference COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/reference.py $<TARGET_FILE:degraded>)
        add_test(NAME fields_reference COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/fields.py $<TARGET_FILE:degraded>)
        add_test(NAME vhs_geometry COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/experiments/vhs/geometry.py $<TARGET_FILE:degraded> --check)
        add_test(NAME vhs_crosstalk COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/experiments/vhs/crosstalk.py $<TARGET_FILE:degraded> --check)
        add_test(NAME vhs_comb COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/experiments/vhs/comb.py $<TARGET_FILE:degraded> --check)
        add_test(NAME vhs_detail COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/experiments/vhs/detail.py $<TARGET_FILE:degraded> --check)
        add_test(NAME vhs_overwrite COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/experiments/vhs/overwrite.py $<TARGET_FILE:degraded> --check)
        add_test(NAME vhs_image COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/vhs_image.py $<TARGET_FILE:degraded>)
        add_test(NAME vhs_playback COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/vhs.py $<TARGET_FILE:degraded>)
        add_test(NAME vhs_audit COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/vhs_audit.py $<TARGET_FILE:degraded>)
        add_test(NAME pal_vhs_bench COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/experiments/pal-vhs/compare.py
            $<TARGET_FILE:degraded> $<TARGET_FILE:degraded> --check)
        add_test(NAME video_input COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/video.py $<TARGET_FILE:degraded>)
        find_program(DG_FFMPEG ffmpeg)
        find_program(DG_FFPROBE ffprobe)
        find_program(DG_MAGICK magick)
        if(DG_FFMPEG AND DG_FFPROBE)
            add_test(NAME field_order COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/field_order.py $<TARGET_FILE:degraded>)
            execute_process(COMMAND "${DG_FFMPEG}" -hide_banner -encoders
                OUTPUT_VARIABLE encoders ERROR_QUIET)
            if(encoders MATCHES "libx264 ")
                if(DG_MAGICK AND encoders MATCHES "libx264rgb ")
                    add_test(NAME pal_presets COMMAND ${Python3_EXECUTABLE}
                        ${CMAKE_CURRENT_SOURCE_DIR}/modules/pal/test.py $<TARGET_FILE:degraded>)
                else()
                    message(STATUS "pal_presets skipped: requires magick and libx264rgb")
                endif()
                if(encoders MATCHES "libx264rgb " AND encoders MATCHES " flac ")
                    add_test(NAME pal_continuous COMMAND ${Python3_EXECUTABLE}
                        ${CMAKE_CURRENT_SOURCE_DIR}/modules/pal/test_continuous.py $<TARGET_FILE:degraded>)
                endif()
                if(encoders MATCHES " aac ")
                    add_test(NAME av_pipeline COMMAND ${Python3_EXECUTABLE}
                        ${CMAKE_CURRENT_SOURCE_DIR}/tests/av.py $<TARGET_FILE:degraded>)
                endif()
                add_test(NAME media_pipeline COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/pipeline.py $<TARGET_FILE:degraded>)
            endif()
        endif()
        add_test(NAME camera_history COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/experiments/pal-fields/camera.py $<TARGET_FILE:degraded>)
        add_test(NAME camera_fields COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/experiments/pal-fields/study.py)
        if(DG_VIDEO_STUDY)
            add_test(NAME video_study COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/experiments/video-study/check.py $<TARGET_FILE_DIR:title>)
        endif()
    endif()
endif()
