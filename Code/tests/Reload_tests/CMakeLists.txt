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
project(Reload_tests)

# Tests of the real DataConcentrator reloading its config. It's compiled in here (as it is for the Integration_tests),
# which is why these can't be in the ODC_tests: they have their own stand-in class called DataConcentrator.
# They only use Null ports, so unlike the Integration_tests they don't need any port libraries or the console UI.
file(GLOB ${PROJECT_NAME}_SRC *.cpp *.h ../../opendatacon/DataConcentrator.cpp ../../opendatacon/DataConnector.cpp)

add_test_executable(${PROJECT_NAME} ${${PROJECT_NAME}_SRC} $<TARGET_OBJECTS:VersionStrings>)
target_compile_definitions(${PROJECT_NAME} PRIVATE MAIN_EXE)
target_link_libraries(${PROJECT_NAME} CAPI)
#the plugins that the tests load
add_dependencies(${PROJECT_NAME} TCPLogging SyslogLogging CTestModule)
if(TARGET LuaCodecs)
	add_dependencies(${PROJECT_NAME} LuaCodecs)
	target_compile_definitions(${PROJECT_NAME} PRIVATE ODC_LUA_CODECS)
endif()
