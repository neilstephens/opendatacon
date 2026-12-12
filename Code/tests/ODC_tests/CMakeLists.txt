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
project(ODC_tests)

file(GLOB ${PROJECT_NAME}_SRC *.cpp *.h)

add_test_executable(${PROJECT_NAME} ${${PROJECT_NAME}_SRC})
target_link_libraries(${PROJECT_NAME} CAPI)

#the Protobuf codec's descriptor sets, made by protobuf/generate.sh. ProtoWireTests.cpp uses the codec's own header.
target_compile_definitions(${PROJECT_NAME} PRIVATE ODC_PROTOBUF_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/protobuf")
target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_SOURCE_DIR}/Code/Libs/ODC)

if(WIN32 AND ODC_HAS_STD_CLOCK_CAST)
	target_compile_definitions(${PROJECT_NAME} PRIVATE ODC_TEST_CLOCK_CAST)
endif()

if(TARGET LuaTransform)
	target_compile_definitions(${PROJECT_NAME} PRIVATE TEST_LUA_TRANSFORM)
	add_dependencies(${PROJECT_NAME} LuaTransform)
endif()

# the TLS tests make their certificates with OpenSSL (when the library has it)
if(ODC_ASIO_SSL)
	target_compile_definitions(${PROJECT_NAME} PRIVATE ODC_ASIO_SSL)
endif()
