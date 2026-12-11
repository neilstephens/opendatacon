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
project(ODCProtobuf LANGUAGES C CXX)

#upb (protobuf's runtime, as the php-upb amalgamation) and utf8_range, vendored in the upb directory (see UPDATE.md there)
set(UPB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/upb)
add_library(upb STATIC ${UPB_DIR}/php-upb.c ${UPB_DIR}/utf8_range.c)
target_include_directories(upb SYSTEM PUBLIC ${UPB_DIR})
set_target_properties(upb PROPERTIES C_STANDARD 99 POSITION_INDEPENDENT_CODE ON FOLDER libs)
if(NOT MSVC)
	target_compile_options(upb PRIVATE -w)
endif()

add_library(${PROJECT_NAME} SHARED ProtobufCodec.cpp SparkplugBDescriptor.h)
target_link_libraries(${PROJECT_NAME} ODC upb)
install(TARGETS ${PROJECT_NAME} LIBRARY DESTINATION ${INSTALLDIR_SHARED} ARCHIVE DESTINATION ${INSTALLDIR_LIBS} RUNTIME DESTINATION ${INSTALLDIR_SHARED})
set_target_properties(${PROJECT_NAME} PROPERTIES FOLDER libs)
