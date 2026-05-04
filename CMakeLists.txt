cmake_minimum_required(VERSION 3.16)

project(BMS_ctrl LANGUAGES CXX)

set(CMAKE_AUTOMOC ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets SerialPort)
find_package(Qt6 OPTIONAL_COMPONENTS SerialBus)

qt_add_executable(BMS_ctrl
    main.cpp
    mainwindow.cpp
    mainwindow.h
    canframedata.h
    cantransport.cpp
    cantransport.h
    bmsdatamodel.cpp
    bmsdatamodel.h
    bmsprotocol.cpp
    bmsprotocol.h
    commandlogger.cpp
    commandlogger.h
)

target_link_libraries(BMS_ctrl PRIVATE Qt6::Widgets Qt6::SerialPort)

if(TARGET Qt6::SerialBus)
    target_compile_definitions(BMS_ctrl PRIVATE HAS_QT_SERIALBUS)
    target_link_libraries(BMS_ctrl PRIVATE Qt6::SerialBus)
endif()

if(WIN32)
    target_link_libraries(BMS_ctrl PRIVATE winusb setupapi)
endif()
