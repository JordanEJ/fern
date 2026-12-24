add_executable(FernAmsTest AmsTest.cpp)

target_include_directories(FernAmsTest PRIVATE ../../src)

target_link_libraries(FernAmsTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(FernAmsTest)
