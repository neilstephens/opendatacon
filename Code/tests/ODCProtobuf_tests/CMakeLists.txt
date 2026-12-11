project(ODCProtobuf_tests)

add_test_executable(${PROJECT_NAME} CatchTestStart.cpp ProtobufTests.cpp)
target_link_libraries(${PROJECT_NAME} ODCProtobuf)
target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_SOURCE_DIR}/Code/tests/ODC_tests)
target_compile_definitions(${PROJECT_NAME} PRIVATE ODC_PROTOBUF_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
