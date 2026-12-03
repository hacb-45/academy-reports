cmake_minimum_required(VERSION 3.22)
project(academy_reports VERSION 0.1.0 LANGUAGES C CXX)

# --- Language standard (binding: C++20, no compiler extensions) -------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Statically link the MSVC runtime (/MT) so the Windows exe is self-contained --
# no dependency on the VC++ redistributable (vcruntime140.dll / msvcp140.dll),
# which a clean Windows machine may not have. Honored via CMP0091 (NEW since 3.15).
if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Put executables in build/<preset>/bin/ (the QA handbook expects this path)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# Threads: std::thread/std::mutex need the platform threading lib (-pthread).
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

# --- Warnings-as-errors, applied to OUR targets only ------------------------
# An INTERFACE library carries settings, not code. Linking it to a target
# gives that target these flags. Third-party code (Catch2) doesn't get them.
add_library(academy_warnings INTERFACE)
if(MSVC)
  target_compile_options(academy_warnings INTERFACE /W4 /permissive- /WX)
  # MSVC deprecates standard C functions (getenv, etc.) as "unsafe" (C4996).
  # They're standard C++; silence that non-standard warning so /WX stays usable.
  target_compile_definitions(academy_warnings INTERFACE _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(academy_warnings INTERFACE
    -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
endif()

# --- cpp-httplib (embedded localhost HTTP server, header-only, pinned) -------
include(FetchContent)
set(HTTPLIB_INSTALL OFF CACHE BOOL "" FORCE)  # don't ship httplib's headers/cmake in our package
# Force the OPTIONAL deps OFF. httplib auto-links OpenSSL/zlib/brotli if they
# happen to be installed on the BUILD machine (they are on the CI Windows runner),
# which makes the exe depend on e.g. libssl-3-x64.dll at runtime -- a DLL the
# target machine won't have. We only serve plain localhost HTTP (no TLS), so a
# self-contained, dependency-free build is exactly what we want.
set(HTTPLIB_USE_OPENSSL_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_ZLIB_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_BROTLI_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
FetchContent_Declare(httplib
  GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
  GIT_TAG        v0.15.3
)
FetchContent_MakeAvailable(httplib)

# --- Core library: all the real code, everything except main() --------------
# Both the app and the tests link this, so the tests exercise the same code.
add_library(academy_core
  src/util/version.cpp
  src/domain/teaching_calendar.cpp
  src/validation/normalize.cpp
  src/validation/import_outcome.cpp
  src/validation/name_matcher.cpp
  src/adapters/csv/csv.cpp
  src/adapters/sqlite/connection.cpp
  src/adapters/sqlite/transaction.cpp
  src/adapters/sqlite/statement.cpp
  src/adapters/sqlite/migrations.cpp
  src/adapters/sqlite/sqlite_repository.cpp
  src/ports/clock.cpp
  src/ports/logger.cpp
  src/services/roster_service.cpp
  src/services/import_service.cpp
  src/services/compile_service.cpp
  src/cli/cli.cpp
  src/render/month_grid.cpp
  src/render/html.cpp
  src/app/synchronized_app.cpp
  src/gui/http/server.cpp
  src/gui/http/assets.cpp
)
target_include_directories(academy_core PUBLIC src)
target_link_libraries(academy_core PUBLIC Threads::Threads httplib::httplib)
target_link_libraries(academy_core PRIVATE academy_warnings academy_sqlite)

# --- SQLite: prefer a vendored amalgamation, fall back to the system lib ------
# Your SRS vendors the amalgamation for hermetic builds. Drop sqlite3.c/sqlite3.h
# into third_party/sqlite/ and it is used automatically; otherwise the system
# libsqlite3-dev is used (enough to build and test the wrapper).
if(EXISTS ${CMAKE_SOURCE_DIR}/third_party/sqlite/sqlite3.c)
  add_library(academy_sqlite STATIC third_party/sqlite/sqlite3.c)
  target_include_directories(academy_sqlite PUBLIC third_party/sqlite)
  message(STATUS "SQLite: vendored amalgamation")
else()
  find_package(SQLite3 REQUIRED)
  add_library(academy_sqlite INTERFACE)
  target_link_libraries(academy_sqlite INTERFACE SQLite::SQLite3)
  message(STATUS "SQLite: system libsqlite3")
endif()

# --- The application ---------------------------------------------------------
add_executable(academy src/main.cpp)
target_link_libraries(academy PRIVATE academy_core academy_warnings)

# --- Optional desktop GUI (Dear ImGui + GLFW + OpenGL) -----------------------
# A friendlier admin front-end -- another thin layer over SynchronizedApp, like
# the HTTP server. Behind an option so the core/CLI build and the CI test job are
# unaffected when off. Dear ImGui (MIT), GLFW (zlib), portable-file-dialogs (MIT)
# are all permissive and static-linkable, so the Windows exe stays self-contained.
option(ACADEMY_BUILD_GUI "Build the Dear ImGui desktop app (academy-gui)" ON)
if(ACADEMY_BUILD_GUI)
  find_package(OpenGL REQUIRED)

  # GLFW (window + input + GL context), built static, no docs/tests/examples.
  set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
  # X11 only: GLFW 3.4 also builds a Wayland backend by default, which needs
  # wayland-scanner + wayland-protocols at build time. X11 keeps the build deps
  # to xorg-dev and still runs on Wayland sessions via XWayland. (No effect on
  # Windows.)
  set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_X11 ON CACHE BOOL "" FORCE)
  # Match our static MSVC runtime (/MT): GLFW defaults to the DLL runtime, which
  # would clash with the exe at link time (LNK2038). Harmless off-MSVC.
  set(USE_MSVC_RUNTIME_LIBRARY_DLL OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG        3.4
  )
  FetchContent_MakeAvailable(glfw)

  # Dear ImGui ships no CMakeLists -- SOURCE_SUBDIR points at a non-existent dir
  # so MakeAvailable just populates the sources; we compile our own static lib.
  FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.91.5
    SOURCE_SUBDIR  do-not-add-subdirectory
  )
  FetchContent_MakeAvailable(imgui)
  add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
  )
  # SYSTEM: third-party headers -- keep our -Wconversion/-Wshadow/-Werror off them.
  target_include_directories(imgui SYSTEM PUBLIC
    ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
  target_link_libraries(imgui PUBLIC glfw OpenGL::GL)

  # portable-file-dialogs: a single MIT header. Populate only (no add_subdirectory).
  FetchContent_Declare(pfd
    GIT_REPOSITORY https://github.com/samhocevar/portable-file-dialogs.git
    GIT_TAG        0.1.0
    SOURCE_SUBDIR  do-not-add-subdirectory
  )
  FetchContent_MakeAvailable(pfd)

  add_executable(academy-gui
    src/gui/imgui/main.cpp
    src/gui/imgui/app_window.cpp
  )
  target_link_libraries(academy-gui PRIVATE
    academy_core academy_warnings imgui glfw OpenGL::GL)
  target_include_directories(academy-gui SYSTEM PRIVATE ${pfd_SOURCE_DIR})
endif()

# --- Packaging (CPack): a self-contained "unzip and run" archive -------------
# `cpack` after a release build produces academy-reports-<ver>-<OS>.(zip|tar.gz)
# containing bin/academy[.exe] + the operator guide + a quickstart. The Windows
# .exe itself is produced by the CI windows-release job (no cross-compiler here).
install(TARGETS academy RUNTIME DESTINATION bin)
if(ACADEMY_BUILD_GUI)
  install(TARGETS academy-gui RUNTIME DESTINATION bin)
endif()
install(FILES Docs/CLI_GUIDE.md DESTINATION . RENAME GUIDE.md)
install(FILES packaging/QUICKSTART.txt DESTINATION .)
set(CPACK_PACKAGE_NAME "academy-reports")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Academy Monthly Report System")
set(CPACK_PACKAGE_FILE_NAME "academy-reports-${PROJECT_VERSION}-${CMAKE_SYSTEM_NAME}")
if(WIN32)
  set(CPACK_GENERATOR "ZIP")
else()
  set(CPACK_GENERATOR "TGZ;ZIP")
endif()
include(CPack)

# --- Tests (Catch2 v3, pinned tag) -------------------------------------------
include(FetchContent)
FetchContent_Declare(Catch2
  GIT_REPOSITORY https://github.com/catchorg/Catch2.git
  GIT_TAG        v3.7.1
)
FetchContent_MakeAvailable(Catch2)

enable_testing()
add_executable(academy_tests
  tests/unit/version_test.cpp
  tests/unit/period_test.cpp
  tests/unit/teaching_calendar_test.cpp
  tests/unit/normalize_test.cpp
  tests/unit/import_outcome_test.cpp
  tests/unit/name_matcher_test.cpp
  tests/unit/csv_test.cpp
  tests/unit/connection_test.cpp
  tests/unit/transaction_test.cpp
  tests/unit/statement_test.cpp
  tests/unit/sqlite_repository_test.cpp
  tests/unit/roster_service_test.cpp
  tests/unit/import_service_test.cpp
  tests/unit/compile_service_test.cpp
  tests/unit/compile_golden_test.cpp
  tests/unit/synchronized_app_test.cpp
  tests/unit/http_server_test.cpp
  tests/unit/cli_test.cpp
  tests/unit/month_grid_test.cpp
  tests/unit/html_test.cpp
  tests/unit/ports_test.cpp
)
target_link_libraries(academy_tests PRIVATE
  academy_core academy_warnings academy_sqlite Catch2::Catch2WithMain)

# Tests include shared doubles as "support/fakes.h" -- put tests/ on the path.
target_include_directories(academy_tests PRIVATE tests)
# The golden-file test needs the source-tree path to find tests/golden/.
target_compile_definitions(academy_tests PRIVATE ACADEMY_SOURCE_DIR="${CMAKE_SOURCE_DIR}")

list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
include(Catch)
# PRE_TEST discovery: enumerate tests at ctest time, not BUILD time. Running the
# (sanitizer-instrumented) binary at build time breaks the linux-tsan build on
# kernels with high ASLR entropy (ThreadSanitizer "unexpected memory mapping").
catch_discover_tests(academy_tests DISCOVERY_MODE PRE_TEST)
