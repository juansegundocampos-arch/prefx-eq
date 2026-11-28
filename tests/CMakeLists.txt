add_executable (rq_core_tests test_core.cpp)
target_link_libraries (rq_core_tests PRIVATE rq_core)
add_test (NAME rq_core_tests COMMAND rq_core_tests)
