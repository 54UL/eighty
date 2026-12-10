cmake_minimum_required(VERSION 3.20)

project(Entry)
set(CMAKE_CXX_STANDARD 17)

set(ENTRY_HEADERS
    include/main.hpp
)

set(ENTRY_SOURCES
    src/main.cpp
)

# Windows executable icon
if(WIN32)
    list(APPEND ENTRY_SOURCES app.rc)
endif()

find_package(spdlog CONFIG REQUIRED)
add_executable(Entry ${ENTRY_HEADERS} ${ENTRY_SOURCES})

# Suppress console window in Release builds (GUI subsystem).
# Debug/RelWithDebInfo keep the console for spdlog output.
if(WIN32)
    set_target_properties(Entry PROPERTIES
        WIN32_EXECUTABLE $<IF:$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>,TRUE,FALSE>
    )
    # Keep using main() as entry point even under /SUBSYSTEM:WINDOWS
    target_link_options(Entry PRIVATE
        $<$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>:/ENTRY:mainCRTStartup>
    )
endif()

target_include_directories(Entry
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

target_link_libraries(Entry PUBLIC EIGHTY_CORE)

# Copy runtime config directory next to the executable after every build.
# This makes the app runnable from the build output (dev) and from a zip (release).
set(EIGHTY_CONFIG_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../config")
add_custom_command(TARGET Entry POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${EIGHTY_CONFIG_DIR}"
        "$<TARGET_FILE_DIR:Entry>/config"
    COMMENT "Copying config/ -> build output"
)

# Copy Vosk DLLs next to executable when Vosk is enabled
if(EIGHTY_HAS_VOSK)
    set(VOSK_DLL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Core/external/vosk")
    foreach(VOSK_DLL libvosk.dll libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll)
        if(EXISTS "${VOSK_DLL_DIR}/${VOSK_DLL}")
            add_custom_command(TARGET Entry POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${VOSK_DLL_DIR}/${VOSK_DLL}"
                    "$<TARGET_FILE_DIR:Entry>"
                COMMENT "Copying ${VOSK_DLL} -> build output"
            )
        endif()
    endforeach()
endif()
