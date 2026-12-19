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

project(C_API_tests)

file(GLOB ${PROJECT_NAME}_SRC *.cpp *.c *.h)

add_library(legacy_c_api_test SHARED fixtures/legacy_c_api.c)
add_executable(${PROJECT_NAME} ${${PROJECT_NAME}_SRC})
add_dependencies(${PROJECT_NAME} legacy_c_api_test)
target_compile_definitions(${PROJECT_NAME} PRIVATE LEGACY_C_API_LIBRARY="$<TARGET_FILE:legacy_c_api_test>")
target_link_libraries(${PROJECT_NAME} ODC CAPI ${DL})
odc_apply_common_pch(${PROJECT_NAME})
#a Lua codec is loaded from its plugin (where it's built), as opendatacon does
if(TARGET LuaCodecs)
	add_dependencies(${PROJECT_NAME} LuaCodecs)
	target_compile_definitions(${PROJECT_NAME} PRIVATE ODC_LUA_CODECS)
endif()

# PCH is C++-only
set_source_files_properties(mock_c_port.c mock_c_transform.c PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

# Export symbols so GetCurrentModule() + LoadSymbol can find mock C API functions
set_property(TARGET ${PROJECT_NAME} PROPERTY ENABLE_EXPORTS ON)

install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION ${INSTALLDIR_BINS})
set_target_properties(${PROJECT_NAME} PROPERTIES FOLDER tests)
_odc_test_log_level_args(_odc_test_args)
_odc_test_command(${PROJECT_NAME} _odc_test_cmd)
add_test(NAME CTEST_${PROJECT_NAME} COMMAND "${_odc_test_cmd}" ${_odc_test_args})
set_tests_properties(CTEST_${PROJECT_NAME} PROPERTIES TIMEOUT 1200)
