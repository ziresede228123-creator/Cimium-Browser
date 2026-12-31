cmake_minimum_required(VERSION 3.21)

project(cimium VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT WIN32)
    message(FATAL_ERROR
        "cimium — Windows application. Use a Windows host with MSVC and the WebView2 Evergreen Runtime.")
endif()

set(CIMIUM_WEBVIEW2_VERSION "1.0.4443.33" CACHE STRING "WebView2 NuGet SDK version")
set(CIMIUM_WEBVIEW2_PACKAGE_DIR "${CMAKE_BINARY_DIR}/_deps/webview2" CACHE PATH
    "Directory for the downloaded WebView2 NuGet package")

# WebView2LoaderStatic.lib is architecture-specific. The headers are bundled
# so reading the source does not require a package restore; CMake downloads the
# matching import/static library once into the build directory.
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" CIMIUM_PROCESSOR_LOWER)
string(TOLOWER "${CMAKE_GENERATOR_PLATFORM}" CIMIUM_GENERATOR_PLATFORM_LOWER)
if(CIMIUM_GENERATOR_PLATFORM_LOWER MATCHES "arm64")
    set(CIMIUM_WEBVIEW2_ARCH "arm64")
elseif(CIMIUM_GENERATOR_PLATFORM_LOWER MATCHES "win32|x86")
    set(CIMIUM_WEBVIEW2_ARCH "x86")
elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(CIMIUM_WEBVIEW2_ARCH "x86")
elseif(CIMIUM_PROCESSOR_LOWER MATCHES "arm64|aarch64")
    set(CIMIUM_WEBVIEW2_ARCH "arm64")
else()
    set(CIMIUM_WEBVIEW2_ARCH "x64")
endif()

set(CIMIUM_WEBVIEW2_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2")
set(CIMIUM_WEBVIEW2_LIBRARY
    "${CIMIUM_WEBVIEW2_PACKAGE_DIR}/build/native/${CIMIUM_WEBVIEW2_ARCH}/WebView2LoaderStatic.lib")

if(NOT EXISTS "${CIMIUM_WEBVIEW2_LIBRARY}")
    set(CIMIUM_WEBVIEW2_ZIP "${CMAKE_BINARY_DIR}/webview2.${CIMIUM_WEBVIEW2_VERSION}.nupkg")
    message(STATUS "Restoring WebView2 SDK ${CIMIUM_WEBVIEW2_VERSION} (${CIMIUM_WEBVIEW2_ARCH})")
    file(DOWNLOAD
        "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/${CIMIUM_WEBVIEW2_VERSION}/microsoft.web.webview2.${CIMIUM_WEBVIEW2_VERSION}.nupkg"
        "${CIMIUM_WEBVIEW2_ZIP}"
        TLS_VERIFY ON
        STATUS CIMIUM_WEBVIEW2_DOWNLOAD_STATUS
        LOG CIMIUM_WEBVIEW2_DOWNLOAD_LOG)
    list(GET CIMIUM_WEBVIEW2_DOWNLOAD_STATUS 0 CIMIUM_WEBVIEW2_DOWNLOAD_CODE)
    if(NOT CIMIUM_WEBVIEW2_DOWNLOAD_CODE EQUAL 0)
        message(FATAL_ERROR "WebView2 download failed: ${CIMIUM_WEBVIEW2_DOWNLOAD_LOG}")
    endif()
    file(MAKE_DIRECTORY "${CIMIUM_WEBVIEW2_PACKAGE_DIR}")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E tar xf "${CIMIUM_WEBVIEW2_ZIP}"
        WORKING_DIRECTORY "${CIMIUM_WEBVIEW2_PACKAGE_DIR}"
        RESULT_VARIABLE CIMIUM_WEBVIEW2_EXTRACT_RESULT)
    if(NOT CIMIUM_WEBVIEW2_EXTRACT_RESULT EQUAL 0)
        message(FATAL_ERROR "Could not extract the WebView2 NuGet package")
    endif()
endif()

if(NOT EXISTS "${CIMIUM_WEBVIEW2_LIBRARY}")
    message(FATAL_ERROR "WebView2 loader library not found: ${CIMIUM_WEBVIEW2_LIBRARY}")
endif()
if(EXISTS "${CIMIUM_WEBVIEW2_PACKAGE_DIR}/build/native/include/WebView2.h")
    set(CIMIUM_WEBVIEW2_INCLUDE_DIR "${CIMIUM_WEBVIEW2_PACKAGE_DIR}/build/native/include")
endif()

add_executable(cimium WIN32
    src/main.cpp
    src/Browser.cpp
    src/Chrome.cpp
    src/Dialogs.cpp
    src/Theme.cpp
    src/AccountManager.cpp
    src/Database.cpp
    src/ProxyManager.cpp
    src/Ui.cpp
    third_party/sqlite3/sqlite3.c
)

target_include_directories(cimium PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CIMIUM_WEBVIEW2_INCLUDE_DIR}"
)

target_compile_definitions(cimium PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
    SQLITE_THREADSAFE=1
    SQLITE_OMIT_LOAD_EXTENSION
)

if(MSVC)
    target_compile_options(cimium PRIVATE
        /W4 /utf-8
        $<$<COMPILE_LANGUAGE:CXX>:/permissive->
        $<$<COMPILE_LANGUAGE:CXX>:/EHsc>
    )
    set_source_files_properties(third_party/sqlite3/sqlite3.c PROPERTIES COMPILE_OPTIONS "/W0")
    target_link_libraries(cimium PRIVATE
        "${CIMIUM_WEBVIEW2_LIBRARY}"
        ole32 oleaut32 uuid user32 gdi32 gdiplus dwmapi comctl32
        shell32 shlwapi advapi32 version
        ws2_32 winhttp crypt32
    )
else()
    message(FATAL_ERROR "This project currently requires MSVC on Windows")
endif()

set_target_properties(cimium PROPERTIES
    OUTPUT_NAME "cimium"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

include(CTest)
if(BUILD_TESTING)
    # The browser itself is a Windows GUI application. The database and URL
    # normalization checks can be added as a separate native test target on
    # Windows without launching a WebView2 runtime.
endif()
