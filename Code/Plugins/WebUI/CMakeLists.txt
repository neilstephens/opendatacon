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
project(WebUI)

file(GLOB ${PROJECT_NAME}_SRC *.cpp *.h *.def)

add_plugin_library(${PROJECT_NAME} ${${PROJECT_NAME}_SRC})
target_link_libraries(${PROJECT_NAME} simple-web-server)

include(web-assets.cmake)

# Installation does not require the copy-www-files build target to have run.
install(DIRECTORY "www" DESTINATION ".")
install(DIRECTORY "${WEBUI_VENDOR_DIR}/" DESTINATION "www/vendor")

# Keep the build-tree web root next to the plugin, including for multi-config builds.
add_custom_target(copy-www-files ALL
	COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/www" "$<TARGET_FILE_DIR:WebUI>/www"
	COMMAND ${CMAKE_COMMAND} -E rm -rf "$<TARGET_FILE_DIR:WebUI>/www/vendor"
	COMMAND ${CMAKE_COMMAND} -E copy_directory "${WEBUI_VENDOR_DIR}" "$<TARGET_FILE_DIR:WebUI>/www/vendor"
	VERBATIM
)
add_dependencies(WebUI copy-www-files)
