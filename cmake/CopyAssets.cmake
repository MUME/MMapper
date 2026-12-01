# Copies the contents of SRC into DST, skipping the git metadata, the build
# stamps and the README. Several repositories are copied into the same assets
# directory in parallel, so copying their identically named files (.git/,
# README.md) races and can fail.
#
# Usage: cmake -DSRC=<dir> -DDST=<dir> -P CopyAssets.cmake
file(COPY "${SRC}/" DESTINATION "${DST}"
     PATTERN ".git" EXCLUDE
     PATTERN "CMakeLists.txt.*_stamp" EXCLUDE
     PATTERN "README.md" EXCLUDE)
