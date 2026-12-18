add_compile_definitions(MM_TESTING)

include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}/../src
)

include_directories(SYSTEM ${GLM_INCLUDE_DIR})
include_directories(SYSTEM ${IMMER_INCLUDE_DIR})

if(MMAPPER_IS_DEBUG)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        add_compile_options(
            -Wno-extra-semi-stmt
            -Wno-missing-noreturn
            -Wno-unreachable-code-return
            -Wno-unused-const-variable
            -Wno-unused-function
            -Wno-unused-parameter
            -Wno-unused-template
            -Wno-unused-variable
            -Werror=unused-result
        )
    endif()
endif()

# Glyph atlas
set(TestFont_SRCS TestFont.cpp)
add_executable(TestFont ${TestFont_SRCS})
add_dependencies(TestFont mm_test mm_shared)
target_link_libraries(TestFont
        mm_test
        mm_shared
        Qt6::Gui
        Qt6::Test
        Qt6::Widgets
        coverage_config
        mm_map
)
target_include_directories(TestFont PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestFont PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
  TestFont PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  CXX_EXTENSIONS OFF
  COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestFont COMMAND TestFont)

# Common test library
add_library(mm_test STATIC
    ../src/configuration/configuration.cpp
    ../src/configuration/configuration.h
    ../src/configuration/GroupConfig.cpp
    ../src/configuration/GroupConfig.h
    ../src/observer/gameobserver.cpp
    ../src/observer/gameobserver.h
    ../src/proxy/GmcpMessage.cpp
    ../src/proxy/GmcpMessage.h
)
set_target_properties(mm_test PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    COMPILE_FLAGS "${WARNING_FLAGS}"
)
target_link_libraries(mm_test
    mm_global
    Qt6::Core
    Qt6::Network
    coverage_config
)

# Clock
set(TestClock_SRCS testclock.cpp)
add_executable(TestClock ${TestClock_SRCS})
add_dependencies(TestClock mm_test mm_shared)
target_link_libraries(TestClock
        mm_test
        mm_shared
        Qt6::Network
        Qt6::Gui
        Qt6::Test
        Qt6::Widgets
        coverage_config
        mm_map
)
target_include_directories(TestClock PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestClock PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
  TestClock PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  CXX_EXTENSIONS OFF
  COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestClock COMMAND TestClock)

# Expandora
set(TestExpandoraCommon_SRCS testexpandoracommon.cpp)
add_executable(TestExpandoraCommon ${TestExpandoraCommon_SRCS})
add_dependencies(TestExpandoraCommon mm_test mm_shared mm_map)
target_link_libraries(TestExpandoraCommon
        mm_map
        mm_shared
        mm_test
        Qt6::Gui
        Qt6::Network
        Qt6::Test
        Qt6::Widgets
        coverage_config
)
target_include_directories(TestExpandoraCommon PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestExpandoraCommon PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
  TestExpandoraCommon PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  CXX_EXTENSIONS OFF
  COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestExpandoraCommon COMMAND TestExpandoraCommon)

# Parser
set(TestParser_SRCS testparser.cpp)
add_executable(TestParser ${TestParser_SRCS})
add_dependencies(TestParser mm_test mm_global mm_map)
target_link_libraries(TestParser
        mm_map
        mm_test
        mm_global
        Qt6::Gui
        Qt6::Network
        Qt6::Test
        Qt6::Widgets
        coverage_config)
set_target_properties(
  TestParser PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  CXX_EXTENSIONS OFF
  COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestParser COMMAND TestParser)

# Proxy
set(TestProxy_SRCS TestProxy.cpp)
add_executable(TestProxy ${TestProxy_SRCS})
add_dependencies(TestProxy mm_test mm_shared)
target_link_libraries(TestProxy mm_test mm_shared Qt6::Test coverage_config
        mm_map
)
target_include_directories(TestProxy PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestProxy PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
  TestProxy PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  CXX_EXTENSIONS OFF
  COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestProxy COMMAND TestProxy)

# MainWindow
set(TestMainWindow_SRCS TestMainWindow.cpp)
add_executable(TestMainWindow ${TestMainWindow_SRCS})
add_dependencies(TestMainWindow mm_test mm_shared mm_map)
target_link_libraries(TestMainWindow
        mm_map
        mm_shared
        mm_test
        Qt6::Network
        Qt6::Test
        Qt6::Widgets
        Qt6::OpenGL
        coverage_config
)
target_include_directories(TestMainWindow PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(
  TestMainWindow PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  CXX_EXTENSIONS OFF
  COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestMainWindow COMMAND TestMainWindow)

# Global
set(TestGlobal_SRCS TestGlobal.cpp)
add_executable(TestGlobal ${TestGlobal_SRCS})
add_dependencies(TestGlobal mm_global)
target_link_libraries(TestGlobal
        mm_global
        Qt6::Gui
        Qt6::Test
        Qt6::Widgets
        coverage_config)
set_target_properties(
  TestGlobal PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  CXX_EXTENSIONS OFF
  COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestGlobal COMMAND TestGlobal)

# Group
set(TestGroup_SRCS TestGroup.cpp)
add_executable(TestGroup ${TestGroup_SRCS})
add_dependencies(TestGroup mm_test mm_shared mm_map)
target_link_libraries(TestGroup
        mm_map
        mm_shared
        mm_test
        Qt6::Gui
        Qt6::Network
        Qt6::Test
        Qt6::Widgets
        coverage_config
)
target_include_directories(TestGroup PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestGroup PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
        TestGroup PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestGroup COMMAND TestGroup)

# Map
set(TestMap_SRCS
        TestMap.cpp
)
add_executable(TestMap ${TestMap_SRCS})
add_dependencies(TestMap mm_test mm_global mm_map)
target_link_libraries(TestMap
        mm_map
        mm_test
        mm_global
        Qt6::Gui
        Qt6::Network
        Qt6::Test
        Qt6::Widgets
        coverage_config)
set_target_properties(
        TestMap PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestMap COMMAND TestMap)

# Adventure
set(TestAdventure_SRCS testadventure.cpp testadventure.h)
add_executable(TestAdventure ${TestAdventure_SRCS})
add_dependencies(TestAdventure mm_test mm_shared)
target_link_libraries(TestAdventure mm_test mm_shared Qt6::Widgets Qt6::Network Qt6::Test coverage_config
        mm_map
)
target_include_directories(TestAdventure PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestAdventure PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
        TestAdventure PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestAdventure COMMAND TestAdventure)

# AnsiColor
set(TestAnsiColor_SRCS TestAnsiColor.cpp TestAnsiColor.h)
add_executable(TestAnsiColor ${TestAnsiColor_SRCS})
add_dependencies(TestAnsiColor mm_test mm_shared)
target_link_libraries(TestAnsiColor mm_test mm_shared Qt6::Widgets Qt6::Test coverage_config
        mm_map
)
target_include_directories(TestAnsiColor PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestAnsiColor PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
        TestAnsiColor PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestAnsiColor COMMAND TestAnsiColor)

# Comms
set(TestComms_SRCS
        testcomms.cpp
        testcomms.h
        )
add_executable(TestComms ${TestComms_SRCS})
add_dependencies(TestComms mm_test mm_shared)
target_link_libraries(TestComms mm_test mm_shared Qt6::Widgets Qt6::Network Qt6::Test coverage_config
        mm_map
)
target_include_directories(TestComms PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestComms PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
        TestComms PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestComms COMMAND TestComms)

# AutoLogger
set(TestAutoLogger TestAutoLogger.cpp TestAutoLogger.h)
add_executable(TestAutoLogger ${TestAutoLogger})
add_dependencies(TestAutoLogger mm_shared mm_global)
target_link_libraries(TestAutoLogger mm_shared mm_global mm_test mm_map Qt6::Test coverage_config)
target_include_directories(TestAutoLogger PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestAutoLogger PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
        TestAutoLogger PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestAutoLogger COMMAND TestAutoLogger)

# Timer
set(TestTimer TestCTimers.cpp)
add_executable(TestTimer ${TestTimer})
add_dependencies(TestTimer mm_shared mm_global)
target_link_libraries(TestTimer mm_shared mm_global mm_test mm_map Qt6::Test coverage_config)
target_include_directories(TestTimer PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestTimer PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
        TestTimer PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestTimer COMMAND TestTimer)

# Remote edit draft store
set(TestRemoteEditDraftStore TestRemoteEditDraftStore.cpp)
add_executable(TestRemoteEditDraftStore ${TestRemoteEditDraftStore})
add_dependencies(TestRemoteEditDraftStore mm_shared mm_global)
target_link_libraries(TestRemoteEditDraftStore mm_shared mm_global mm_test mm_map Qt6::Test coverage_config)
target_include_directories(TestRemoteEditDraftStore PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestRemoteEditDraftStore PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
        TestRemoteEditDraftStore PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestRemoteEditDraftStore COMMAND TestRemoteEditDraftStore)

# Room panel mob
set(RoomMob roompanel/TestRoomMob.cpp)
add_executable(TestRoomMob ${RoomMob})
add_dependencies(TestRoomMob mm_shared mm_global)
target_link_libraries(TestRoomMob mm_shared mm_global mm_test mm_map Qt6::Test Qt6::Gui Qt6::Widgets coverage_config)
target_include_directories(TestRoomMob PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestRoomMob PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
        TestRoomMob PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestRoomMob COMMAND TestRoomMob)


# Room panel mobs
set(RoomMobs roompanel/TestRoomMobs.cpp)
add_executable(TestRoomMobs ${RoomMobs})
add_dependencies(TestRoomMobs mm_shared mm_global)
target_link_libraries(TestRoomMobs mm_shared mm_global mm_test mm_map Qt6::Test Qt6::Gui Qt6::Widgets coverage_config)
target_include_directories(TestRoomMobs PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestRoomMobs PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
        TestRoomMobs PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestRoomMobs COMMAND TestRoomMobs)

# Room panel manager
set(RoomManager roompanel/TestRoomManager.cpp)
add_executable(TestRoomManager ${RoomManager})
add_dependencies(TestRoomManager mm_test mm_shared)
target_link_libraries(TestRoomManager mm_test mm_shared Qt6::Test Qt6::Gui Qt6::Widgets coverage_config
        mm_map
)
target_include_directories(TestRoomManager PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestRoomManager PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
        TestRoomManager PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestRoomManager COMMAND TestRoomManager)

# HotkeyManager
set(TestHotkeyManager_SRCS TestHotkeyManager.cpp TestHotkeyManager.h)
add_executable(TestHotkeyManager ${TestHotkeyManager_SRCS})
add_dependencies(TestHotkeyManager mm_test mm_shared mm_map)
target_link_libraries(TestHotkeyManager mm_map mm_shared mm_test Qt6::Test Qt6::Network coverage_config
)
target_include_directories(TestHotkeyManager PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestHotkeyManager PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
        TestHotkeyManager PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestHotkeyManager COMMAND TestHotkeyManager)

# Media
set(TestMedia_SRCS TestMedia.cpp TestMedia.h)
add_executable(TestMedia ${TestMedia_SRCS})
add_dependencies(TestMedia mm_test mm_shared)
target_link_libraries(TestMedia mm_test mm_shared Qt6::Gui Qt6::Test coverage_config
        mm_map
)
target_include_directories(TestMedia PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestMedia PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
        TestMedia PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestMedia COMMAND TestMedia)

# Client
set(TestClient_SRCS
    TestClient.cpp
    TestClient.h
    ../src/mpi/MumeEditOptions.h
)
add_executable(TestClient ${TestClient_SRCS})
add_dependencies(TestClient mm_test mm_shared)
target_link_libraries(TestClient mm_test mm_shared Qt6::Gui Qt6::Test coverage_config
        mm_map
)
target_include_directories(TestClient PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestClient PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
        TestClient PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestClient COMMAND TestClient)

# Filenames & Seasonal Tilesets
qt_add_resources(filenames_test_QRC ../src/resources/mmapper2.qrc)
set(TestFilenames_SRCS
    TestFilenames.cpp
    TestFilenames.h
    ${filenames_test_QRC}
)
add_executable(TestFilenames ${TestFilenames_SRCS})
add_dependencies(TestFilenames mm_test mm_shared)
target_link_libraries(TestFilenames mm_test mm_shared Qt6::Gui Qt6::Test coverage_config
        mm_map
)
target_include_directories(TestFilenames PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestFilenames PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
    TestFilenames PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestFilenames COMMAND TestFilenames)

# Bounded streaming of sideloaded assets (WASM)
set(TestAssetStreamLoader_SRCS
    TestAssetStreamLoader.cpp
    TestAssetStreamLoader.h
)
add_executable(TestAssetStreamLoader ${TestAssetStreamLoader_SRCS})
add_dependencies(TestAssetStreamLoader mm_test mm_shared)
target_link_libraries(TestAssetStreamLoader mm_test mm_shared Qt6::Gui Qt6::Test coverage_config
        mm_map
)
target_include_directories(TestAssetStreamLoader PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(TestAssetStreamLoader PRIVATE ${CMAKE_BINARY_DIR}/src/Version.cpp)
set_target_properties(
    TestAssetStreamLoader PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    COMPILE_FLAGS "${WARNING_FLAGS}"
)
add_test(NAME TestAssetStreamLoader COMMAND TestAssetStreamLoader)
if(TARGET images_assets)
    # Validate the sideloaded seasonal tiles from the pinned images repository.
    add_dependencies(TestFilenames images_assets)
    set_tests_properties(
        TestFilenames PROPERTIES
        ENVIRONMENT "MMAPPER_TEST_ASSETS_DIR=${CMAKE_BINARY_DIR}/${ASSETS_NAME}"
    )
endif()

