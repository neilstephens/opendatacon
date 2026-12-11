# Benchmark of the translation hot path (see Design/PayloadSerialisation/bench/README.md). Not a test: run it by hand.
project(Translation_bench)

add_executable(${PROJECT_NAME} Bench.cpp)
target_link_libraries(${PROJECT_NAME} ODC ${DL})
set_target_properties(${PROJECT_NAME} PROPERTIES FOLDER tests)
