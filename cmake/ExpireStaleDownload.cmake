# ExternalProject only clones again when its generated gitinfo.txt changes, and
# that file does not mention GIT_TAG. The update step would normally check out a
# changed tag, but we disable it to keep builds from touching the repositories.
#
# This removes the download stamps, and any additional stamps given, if the tag
# differs from the one this build directory was last configured with. The next
# build then clones the new tag.
#
# Usage: expire_stale_download(<ExternalProject name> <tag> [<stamp>...])
function(expire_stale_download NAME TAG)
    set(TAG_FILE "${CMAKE_CURRENT_BINARY_DIR}/${NAME}-tag.txt")
    set(PREVIOUS_TAG "")
    if(EXISTS "${TAG_FILE}")
        file(READ "${TAG_FILE}" PREVIOUS_TAG)
    endif()
    if(PREVIOUS_TAG STREQUAL TAG)
        return()
    endif()

    ExternalProject_Get_Property(${NAME} STAMP_DIR)
    # Multi-config generators keep the step stamps in a subdirectory per config.
    file(GLOB_RECURSE DOWNLOAD_STAMPS "${STAMP_DIR}/${NAME}-download")
    file(REMOVE ${DOWNLOAD_STAMPS} "${STAMP_DIR}/${NAME}-gitclone-lastrun.txt" ${ARGN})
    file(WRITE "${TAG_FILE}" "${TAG}")
endfunction()
