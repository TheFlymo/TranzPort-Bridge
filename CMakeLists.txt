cmake_minimum_required(VERSION 3.13)
project(tranzbridge_usb_diag LANGUAGES CXX)

find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBUSB REQUIRED IMPORTED_TARGET libusb-1.0)

add_executable(tranzbridge_usb_diag src/tranzbridge_usb_diag.cpp)
target_compile_features(tranzbridge_usb_diag PRIVATE cxx_std_17)
target_link_libraries(tranzbridge_usb_diag PRIVATE PkgConfig::LIBUSB)

add_executable(tranzbridge_usb_monitor src/tranzbridge_usb_monitor.cpp)
target_compile_features(tranzbridge_usb_monitor PRIVATE cxx_std_17)
target_link_libraries(tranzbridge_usb_monitor PRIVATE PkgConfig::LIBUSB)

add_executable(tranzbridge_usb_output src/tranzbridge_usb_output.cpp)
target_compile_features(tranzbridge_usb_output PRIVATE cxx_std_17)
target_link_libraries(tranzbridge_usb_output PRIVATE PkgConfig::LIBUSB)

if(APPLE)
    add_executable(tranzport_midi_probe src/tranzport_midi_probe.cpp)
    target_compile_features(tranzport_midi_probe PRIVATE cxx_std_17)
    target_compile_options(tranzport_midi_probe PRIVATE -fblocks)
    target_link_libraries(tranzport_midi_probe PRIVATE "-framework CoreMIDI" "-framework CoreFoundation")

    add_executable(tranzport_bridge src/tranzport_bridge.cpp)
    target_compile_features(tranzport_bridge PRIVATE cxx_std_17)
    target_compile_options(tranzport_bridge PRIVATE -fblocks)
    target_link_libraries(tranzport_bridge PRIVATE PkgConfig::LIBUSB "-framework CoreMIDI" "-framework CoreFoundation")
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(tranzport_input_test tests/tranzport_input_test.cpp)
    target_compile_features(tranzport_input_test PRIVATE cxx_std_17)
    target_include_directories(tranzport_input_test PRIVATE src)
    add_test(NAME tranzport_input COMMAND tranzport_input_test)

    add_executable(tranzport_output_test tests/tranzport_output_test.cpp)
    target_compile_features(tranzport_output_test PRIVATE cxx_std_17)
    target_include_directories(tranzport_output_test PRIVATE src)
    add_test(NAME tranzport_output COMMAND tranzport_output_test)

    add_executable(tranzport_midi_bridge_test tests/tranzport_midi_bridge_test.cpp)
    target_compile_features(tranzport_midi_bridge_test PRIVATE cxx_std_17)
    target_include_directories(tranzport_midi_bridge_test PRIVATE src)
    add_test(NAME tranzport_midi_bridge COMMAND tranzport_midi_bridge_test)
endif()
