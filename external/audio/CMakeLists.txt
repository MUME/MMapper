# Handle audio resource integration: use a provided directory or download from Git.
string(TOUPPER "${WITH_AUDIO}" WITH_AUDIO_UPPER)
if(WITH_AUDIO_UPPER STREQUAL "OFF" OR WITH_AUDIO_UPPER STREQUAL "FALSE")
    message(STATUS "Audio resources disabled.")
else()
    set(AUDIO_DOWNLOAD_DIR "${CMAKE_BINARY_DIR}/audio")
    set(AUDIO_ASSETS_STAMP "${AUDIO_DOWNLOAD_DIR}/CMakeLists.txt.assets_stamp")
    set(AUDIO_TARGET_DEPENDENCY "")

    file(MAKE_DIRECTORY "${AUDIO_DOWNLOAD_DIR}")

    # User provides an existing resources directory
    if(IS_ABSOLUTE "${WITH_AUDIO}" OR EXISTS "${WITH_AUDIO}")
        get_filename_component(PROVIDED_AUDIO_AB "${WITH_AUDIO}" ABSOLUTE BASE_DIR "${CMAKE_SOURCE_DIR}")

        if(NOT EXISTS "${PROVIDED_AUDIO_AB}")
            message(FATAL_ERROR "Provided resources directory does not exist: ${PROVIDED_AUDIO_AB}")
        endif()

        set(AUDIO_COPY_STAMP "${AUDIO_DOWNLOAD_DIR}/CMakeLists.txt.copy_stamp")
        add_custom_command(
            OUTPUT "${AUDIO_COPY_STAMP}"
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROVIDED_AUDIO_AB}" "${AUDIO_DOWNLOAD_DIR}"
            COMMAND ${CMAKE_COMMAND} -E touch "${AUDIO_COPY_STAMP}"
            DEPENDS ${PROVIDED_AUDIO_AB}
            COMMENT "Copying provided resources to ${AUDIO_DOWNLOAD_DIR}"
            VERBATIM
        )
        add_custom_target(audio_copy_stamp ALL DEPENDS "${AUDIO_COPY_STAMP}")
        set(AUDIO_TARGET_DEPENDENCY audio_copy_stamp)

    # Download audio from Git repository
    else()
        set(AUDIO_TAG "v26.04.0") # Git tag for the audio resources.

        include(ExternalProject)
        ExternalProject_Add(audio_repo
            GIT_REPOSITORY "https://github.com/MUME/audio"
            GIT_TAG "${AUDIO_TAG}"
            SOURCE_DIR "${AUDIO_DOWNLOAD_DIR}"

            CONFIGURE_COMMAND ""
            BUILD_COMMAND ""
            INSTALL_COMMAND ""
            UPDATE_COMMAND ""
            LOG_DOWNLOAD ON
            LOG_OUTPUT_ON_FAILURE ON
        )
        include(${CMAKE_SOURCE_DIR}/cmake/ExpireStaleDownload.cmake)
        expire_stale_download(audio_repo "${AUDIO_TAG}" "${AUDIO_ASSETS_STAMP}")
        set(AUDIO_TARGET_DEPENDENCY audio_repo)
    endif()

    # For all platforms: copy assets to the sideloaded assets directory
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/${ASSETS_NAME}")
    add_custom_command(
        OUTPUT "${AUDIO_ASSETS_STAMP}"
        COMMAND ${CMAKE_COMMAND} -DSRC=${AUDIO_DOWNLOAD_DIR} -DDST=${CMAKE_BINARY_DIR}/${ASSETS_NAME}
                -P ${CMAKE_SOURCE_DIR}/cmake/CopyAssets.cmake
        COMMAND ${CMAKE_COMMAND} -E touch "${AUDIO_ASSETS_STAMP}"
        DEPENDS "${AUDIO_TARGET_DEPENDENCY}"
        COMMENT "Copying audio assets to ${ASSETS_NAME} directory"
        VERBATIM
    )
    add_custom_target(audio_assets ALL DEPENDS "${AUDIO_ASSETS_STAMP}")
    add_dependencies(audio_assets ${AUDIO_TARGET_DEPENDENCY})
    message(STATUS "Audio assets will be sideloaded: ${CMAKE_BINARY_DIR}/${ASSETS_NAME}")
endif()
