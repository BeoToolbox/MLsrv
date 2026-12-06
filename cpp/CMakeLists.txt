cmake_minimum_required(VERSION 3.20)

# C++20 port of the C# libraries MLsrv and MLsrvControl with C interfaces (include/mlsrv.h, include/mlsrvcontrol.h).
project(MLsrv LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static CRT for all targets: the DLLs and EXEs need no VC++ runtime on the target machine. The C interfaces pass no
# CRT objects (memory to free, FILE*, std:: types) across the DLL boundaries.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Only the C API (and the C++ classes marked MLSRV_CPP_API) leave the shared libraries.
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

if(MSVC)
    add_compile_options(/W4 /utf-8 /permissive- /Zc:__cplusplus)
else()
    add_compile_options(-Wall -Wextra)
endif()

set(MLSRV_SOURCES
    src/MLsrv/BOaudio.cpp
    src/MLsrv/ExtCtrls.cpp
    src/MLsrv/HWpstOfc.cpp
    src/MLsrv/MLctrSrc.cpp
    src/MLsrv/MLgenDev.cpp
    src/MLsrv/MLsrvAdm.cpp
    src/MLsrv/MLsrvBas.cpp
    src/MLsrv/MLsrvSSK.cpp
    src/MLsrv/MLsrvTyp.cpp
    src/MLsrv/MLsysDev.cpp
    src/MLsrv/MLsystem.cpp
    src/MLsrv/PCgenDev.cpp
    src/MLsrv/PCsrc.cpp
    src/MLsrv/PLmsgCtr.cpp
    src/MLsrv/usbdvtp.cpp
)

# USB access to the BeoPort: WinUSB on Windows, libusb-1.0 elsewhere.
if(WIN32)
    list(APPEND MLSRV_SOURCES src/MLsrv/UsbDevice_win.cpp)
    set(MLSRV_USB_LIBRARIES setupapi winusb)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LIBUSB REQUIRED IMPORTED_TARGET libusb-1.0)
    list(APPEND MLSRV_SOURCES src/MLsrv/UsbDevice_libusb.cpp)
    set(MLSRV_USB_LIBRARIES PkgConfig::LIBUSB)
endif()

find_package(Threads REQUIRED)

# ---- mlsrv ----
add_library(mlsrv SHARED ${MLSRV_SOURCES} src/capi/mlsrv_capi.cpp)
target_compile_definitions(mlsrv PRIVATE MLSRV_BUILD)
target_include_directories(mlsrv PUBLIC include PRIVATE src/MLsrv)
target_link_libraries(mlsrv PRIVATE ${MLSRV_USB_LIBRARIES} Threads::Threads)

# ---- mlsrvcontrol ----
# Uses mlsrv only through its C interface (mlsrv.h): the core exists once, in mlsrv, and no C++ crosses the boundary.
add_library(mlsrvcontrol SHARED src/MLsrvControl/MLsrvControl.cpp src/capi/mlsrvcontrol_capi.cpp)
target_compile_definitions(mlsrvcontrol PRIVATE MLSRVCONTROL_BUILD)
target_include_directories(mlsrvcontrol PUBLIC include PRIVATE src/MLsrvControl)
target_link_libraries(mlsrvcontrol PUBLIC mlsrv PRIVATE Threads::Threads)

# ---- beoport-cli ----
# C++ port of dotnet/tools/BeoPort.Cli: development tool, uses mlsrv and mlsrvcontrol only through mlsrv.h and mlsrvcontrol.h.
# Lower case with hyphen, as usual for programs on Linux; the same name on every platform.
add_executable(beoport-cli tools/beoport-cli/beoport-cli.cpp)
target_link_libraries(beoport-cli PRIVATE mlsrvcontrol mlsrv)

# ---- tests ----
# The tests compile the sources directly (MLSRV_STATIC): no export macros, no shared library needed next to the test.
enable_testing()
add_executable(mlsrv_tests
    ${MLSRV_SOURCES}
    test/TestMain.cpp
    test/MLsrvTypTests.cpp
    test/HWpstOfcTests.cpp
    test/MLsystemTests.cpp
    test/MLgenDevTests.cpp
    test/AudioAdminTests.cpp
    test/PCdevicesTests.cpp
)
target_compile_definitions(mlsrv_tests PRIVATE MLSRV_STATIC)
target_include_directories(mlsrv_tests PRIVATE include src/MLsrv test)
target_link_libraries(mlsrv_tests PRIVATE ${MLSRV_USB_LIBRARIES} Threads::Threads)
add_test(NAME mlsrv_tests COMMAND mlsrv_tests)
