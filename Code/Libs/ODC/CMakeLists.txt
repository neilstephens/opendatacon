#	opendatacon
 #
 #	Copyright (c) 2014:
 #
 #		DCrip3fJguWgVCLrZFfA7sIGgvx1Ou3fHfCxnrz4svAi
 #		yxeOtDhDCXf1Z4ApgXvX5ahqQmzRfJ2DoX8S05SqHA==
 #	
 #	Licensed under the Apache License, Version 2.0 (the "License");
 #	you may not use this file except in compliance with the License.
 #	You may obtain a copy of the License at
 #	
 #		http://www.apache.org/licenses/LICENSE-2.0
 #
 #	Unless required by applicable law or agreed to in writing, software
 #	distributed under the License is distributed on an "AS IS" BASIS,
 #	WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 #	See the License for the specific language governing permissions and
 #	limitations under the License.
 # 
project(ODC)

file(GLOB ${PROJECT_NAME}_SRC *.cpp *.h *.def ${CMAKE_SOURCE_DIR}/include/opendatacon/*.h)

include(FetchContent)

FetchContent_Declare(odc_date
	URL https://codeload.github.com/HowardHinnant/date/tar.gz/refs/tags/v3.0.6
	URL_HASH SHA256=19f393877190e346ecbded5df4bbbb9bbfcc5aa57008becafeaacf5ea32d210b
	SOURCE_SUBDIR odc_no_subdirectory)
FetchContent_MakeAvailable(odc_date)

if(NOT WIN32)
	add_library(odc_date_tz STATIC ${odc_date_SOURCE_DIR}/src/tz.cpp)
	set_target_properties(odc_date_tz PROPERTIES POSITION_INDEPENDENT_CODE ON)
	target_include_directories(odc_date_tz SYSTEM PUBLIC ${odc_date_SOURCE_DIR}/include)
	target_compile_definitions(odc_date_tz PUBLIC USE_OS_TZDB=1 HAS_REMOTE_API=0 AUTO_DOWNLOAD=0)
endif()

add_library(${PROJECT_NAME} SHARED ${${PROJECT_NAME}_SRC})
target_include_directories(${PROJECT_NAME} SYSTEM PRIVATE "${odc_date_SOURCE_DIR}/include")
if(WIN32)
	target_compile_definitions(${PROJECT_NAME} PRIVATE ODC_USE_NATIVE_TIME_ZONE=1)
else()
	target_link_libraries(${PROJECT_NAME} odc_date_tz)
	target_compile_definitions(${PROJECT_NAME} PRIVATE ODC_USE_DATE=1)
endif()

odc_apply_common_pch(${PROJECT_NAME})
target_include_directories(${PROJECT_NAME} PUBLIC
	"../JSON"
	"${CMAKE_SOURCE_DIR}/include"
	"${SPDLOG_HOME}/include"
	"${ASIO_HOME}/include")

#the CBOR library used by the translation (de)serialisers
#	(it's a whole json lib with CBOR extension, but the best CBOR interface I've found)
#	header only, and only used internally, so it's a private include
if(NOT EXISTS "${CMAKE_SOURCE_DIR}/Code/submodules/jsoncons/.git")
	execute_process(COMMAND git submodule update --init -- Code/submodules/jsoncons
	WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
endif()
target_include_directories(${PROJECT_NAME} SYSTEM PRIVATE "${CMAKE_SOURCE_DIR}/Code/submodules/jsoncons/include")

#the Protobuf codec's schema and wire format: starwing's lua-protobuf pb.h, a single C header (the Lua binding, pb.c, is in LuaWrappers).
#	Its implementation is compiled once, as C, in pb_impl.c. PB_API=extern, because on Windows the default is dllexport/dllimport.
#	(On MSVC there's no -fvisibility=hidden below, and CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS exports the pb_* functions from ODC.dll. That's harmless: LuaWrappers has its own copy, privately.)
if(NOT EXISTS "${CMAKE_SOURCE_DIR}/Code/submodules/lua-protobuf/.git")
	execute_process(COMMAND git submodule update --init -- Code/submodules/lua-protobuf
	WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
endif()
target_sources(${PROJECT_NAME} PRIVATE pb_impl.c)
target_include_directories(${PROJECT_NAME} SYSTEM PRIVATE "${CMAKE_SOURCE_DIR}/Code/submodules/lua-protobuf")
target_compile_definitions(${PROJECT_NAME} PRIVATE PB_API=extern)
set_source_files_properties(pb_impl.c PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
if(NOT MSVC)
	#third party: no warnings from it, and don't export its functions from libODC
	set_source_files_properties(pb_impl.c PROPERTIES COMPILE_OPTIONS "-w;-fvisibility=hidden")
endif()

set(ODC_ASIO_SSL OFF CACHE BOOL "Enable TLS/SSL is ASIO compiled into libODC (requires OpenSSL)")
if(FULL)
	set(ODC_ASIO_SSL ON CACHE BOOL "Enable TLS/SSL is ASIO compiled into libODC (requires OpenSSL)" FORCE)
endif()

if(ODC_ASIO_SSL)
	message("OpenSSL root dir: ${OPENSSL_ROOT_DIR}")

	# Per-platform OpenSSL linking
	if(WIN32)
		# Static linking on Windows (self-contained installer, no redist needed)
		set(OPENSSL_USE_STATIC_LIBS TRUE)
		set(OPENSSL_MSVC_STATIC_RT TRUE)
	else()
		# Dynamic linking on Linux/macOS (distro .so is PIC-safe, auto-bundled by file(GET_RUNTIME_DEPENDENCIES))
		set(OPENSSL_USE_STATIC_LIBS FALSE)
		set(OPENSSL_MSVC_STATIC_RT FALSE)
	endif()
	set(OPENSSL_USE_STATIC_LIBS ${OPENSSL_USE_STATIC_LIBS} PARENT_SCOPE)
	set(OPENSSL_MSVC_STATIC_RT ${OPENSSL_MSVC_STATIC_RT} PARENT_SCOPE)

	find_package(OpenSSL 3.0 REQUIRED)

	# zlib and zstd are needed by OpenSSL's compression API regardless of static/dynamic linking
	find_package(ZLIB QUIET)
	if(ZLIB_FOUND)
		message(STATUS "Found zlib")
		set(ZLIB_LIB ZLIB::ZLIB)
	endif()

	find_package(zstd QUIET)
	if(zstd_FOUND)
		message(STATUS "Found zstd")
		set(ZSTD_LIB $<IF:$<TARGET_EXISTS:zstd::libzstd_static>,zstd::libzstd_static,zstd::libzstd_shared>)
	endif()

	add_definitions(-DODC_ASIO_SSL)
	message("OpenSSL include dir: ${OPENSSL_INCLUDE_DIR}")
	message("OpenSSL libraries: ${OPENSSL_LIBRARIES}")
	if(WIN32)
		set(ADD_LIBS Crypt32)
	endif()
endif()

target_link_libraries(${PROJECT_NAME} JSON $<$<BOOL:${ODC_ASIO_SSL}>:OpenSSL::SSL> $<$<BOOL:${ODC_ASIO_SSL}>:${ZLIB_LIB}> $<$<BOOL:${ODC_ASIO_SSL}>:${ZSTD_LIB}> ${ADD_LIBS} ${FS})

install(TARGETS ${PROJECT_NAME} LIBRARY DESTINATION ${INSTALLDIR_SHARED} ARCHIVE DESTINATION ${INSTALLDIR_LIBS} RUNTIME DESTINATION ${INSTALLDIR_SHARED})
set_target_properties(${PROJECT_NAME} PROPERTIES FOLDER libs)
