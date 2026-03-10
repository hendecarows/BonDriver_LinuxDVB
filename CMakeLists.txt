cmake_minimum_required(VERSION 3.10)

# Project name
project(BonDriver_LinuxDVB LANGUAGES CXX)

# System Information (for debug)
message(STATUS "System Information")
message(STATUS "System = ${CMAKE_SYSTEM_NAME}")
message(STATUS "C Compiler = ${CMAKE_C_COMPILER_ID}")
message(STATUS "C++ Compiler = ${CMAKE_CXX_COMPILER_ID}")

# Build Type Configuration
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	message(STATUS "Setting build type to 'Release' as none was specified.")
	set(CMAKE_BUILD_TYPE Release CACHE STRING "Choose the type of build." FORCE)
	set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS "Debug" "Release")
endif()

# Options
option(READ_COUNT "Output Read Couont" OFF)
message(STATUS "READ_COUNT is set to: ${READ_COUNT}")

# Other Library
add_subdirectory(plog)

# Package
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

# Source Files
set(SRC_CXX "src")

add_library(
	${PROJECT_NAME}
	SHARED
	${SRC_CXX}/BonDriver_LinuxDVB.cpp
	${SRC_CXX}/char_code_conv.cpp
	${SRC_CXX}/config.cpp
	${SRC_CXX}/io_queue.cpp
	${SRC_CXX}/util.cpp
	${SRC_CXX}/dvb_device.cpp
	${SRC_CXX}/TSMF.cpp
	${SRC_CXX}/crc32.cpp
)

# Standards
# Output Name (Remove "lib" prefix)
set_target_properties(
	${PROJECT_NAME}
	PROPERTIES
	CXX_STANDARD 20
	CXX_STANDARD_REQUIRED ON
	CXX_EXTENSIONS OFF
	PREFIX ""
)

# Include Directory
target_include_directories(
	${PROJECT_NAME}
	PRIVATE
	include
	${SRC_CXX}
)

# Compile Options
target_compile_definitions(
	${PROJECT_NAME}
	PRIVATE
	PLOG_OMIT_LOG_DEFINES
)

if(READ_COUNT)
	target_compile_definitions(
		${PROJECT_NAME}
		PRIVATE
		READ_COUNT
	)
endif()

# Link Library
target_link_libraries(
	${PROJECT_NAME}
	PRIVATE
	Threads::Threads
	m
	dvbv5
	plog::plog
)
