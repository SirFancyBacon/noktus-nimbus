# Luau, the language packs' scripts run in (roadmap: the modding API's phase C). Version 0.740, the one ChronicleTwo pins
# (its port/cmake/luau.cmake), so the two ports share one language. Only the VM and the compiler are built: the game
# compiles a pack's sources itself and never loads bytecode from a pack (Luau doesn't verify bytecode).
# scripts/port/flatpak_sources.py checks the Flatpak manifest stages this download, as it does Kazarov's.
include_guard(GLOBAL)
include(FetchContent)

set(LUAU_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_WEB OFF CACHE BOOL "" FORCE)
FetchContent_Declare(luau
    URL https://codeload.github.com/luau-lang/luau/tar.gz/refs/tags/0.740
    URL_HASH SHA256=419f96e4ecf5a0dd415a2625ea7ea9dc8a407e86d64b25e00936302b25a7afbd
    # Only what the game links is built. Position-independent, as everything is (the top-level CMakeLists.txt).
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(luau)
