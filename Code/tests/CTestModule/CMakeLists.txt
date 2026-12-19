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

project(CTestModule C)

# A C API transform library: what the C API's tests load, as opendatacon does.
# It has no link to the host: it only uses what the host gives it.
add_library(${PROJECT_NAME} MODULE CTestModule.c)
target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_SOURCE_DIR}/include)
# (the header declares the functions without dllexport, and MSVC doesn't allow a definition to add it)
set_target_properties(${PROJECT_NAME} PROPERTIES FOLDER tests WINDOWS_EXPORT_ALL_SYMBOLS ON)
# (the tests that run from the install tree load it from there)
install(TARGETS ${PROJECT_NAME} LIBRARY DESTINATION ${INSTALLDIR_MODULES})
