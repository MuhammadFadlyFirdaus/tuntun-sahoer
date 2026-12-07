#include <unity.h>

#include "ts_types.h"

void setUp() {}
void tearDown() {}

void test_types_compile() { TEST_ASSERT_EQUAL_INT(3, (int)ts::Label::Count); }

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_types_compile);
  return UNITY_END();
}
