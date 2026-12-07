#include <unity.h>

#include "announce.h"

using namespace ts;

void setUp() {}
void tearDown() {}

static bool frame(AnnounceFilter& f, Detection d, uint32_t t, Detection* out) { return f.update(&d, 1, t, out); }

void test_needs_three_frames() {
  AnnounceFilter f;
  Detection out{};
  Detection orang{Label::Orang, 0.8f, 0.5f};
  TEST_ASSERT_FALSE(frame(f, orang, 0, &out));
  TEST_ASSERT_FALSE(frame(f, orang, 200, &out));
  TEST_ASSERT_TRUE(frame(f, orang, 400, &out));
  TEST_ASSERT_EQUAL(Label::Orang, out.label);
}

void test_low_conf_resets() {
  AnnounceFilter f;
  Detection out{};
  const float confs[] = {0.8f, 0.8f, 0.6f, 0.8f};
  uint32_t t = 0;
  for (float c : confs) {
    TEST_ASSERT_FALSE(frame(f, Detection{Label::Orang, c, 0.5f}, t, &out));
    t += 200;
  }
}

void test_cooldown() {
  AnnounceFilter f;
  Detection out{};
  Detection orang{Label::Orang, 0.8f, 0.5f};
  frame(f, orang, 0, &out);
  frame(f, orang, 200, &out);
  TEST_ASSERT_TRUE(frame(f, orang, 400, &out));
  for (uint32_t t = 600; t < 5400; t += 200) TEST_ASSERT_FALSE(frame(f, orang, t, &out));
  TEST_ASSERT_TRUE(frame(f, orang, 5400, &out));
}

void test_priority_tangga_first() {
  AnnounceFilter f;
  Detection out{};
  Detection both[] = {{Label::Orang, 0.9f, 0.5f}, {Label::Tangga, 0.75f, 0.2f}};
  f.update(both, 2, 0, &out);
  f.update(both, 2, 200, &out);
  TEST_ASSERT_TRUE(f.update(both, 2, 400, &out));
  TEST_ASSERT_EQUAL(Label::Tangga, out.label);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.2f, out.cx);
}

void test_force_scan_pick() {
  Detection out{};
  Detection two[] = {{Label::Tangga, 0.52f, 0.1f}, {Label::Orang, 0.55f, 0.9f}};
  TEST_ASSERT_TRUE(pickForceScan(two, 2, 0.5f, &out));
  TEST_ASSERT_EQUAL(Label::Orang, out.label);
  Detection weak{Label::Orang, 0.4f, 0.5f};
  TEST_ASSERT_FALSE(pickForceScan(&weak, 1, 0.5f, &out));
  TEST_ASSERT_FALSE(pickForceScan(nullptr, 0, 0.5f, &out));
}

void test_position() {
  TEST_ASSERT_EQUAL(Position::Kiri, positionFromCx(0.1f));
  TEST_ASSERT_EQUAL(Position::Depan, positionFromCx(0.33f));
  TEST_ASSERT_EQUAL(Position::Depan, positionFromCx(0.5f));
  TEST_ASSERT_EQUAL(Position::Kanan, positionFromCx(0.9f));
}

void test_debounce() {
  Debouncer d(400);
  TEST_ASSERT_TRUE(d.onPress(0));
  TEST_ASSERT_FALSE(d.onPress(100));
  TEST_ASSERT_FALSE(d.onPress(399));
  TEST_ASSERT_TRUE(d.onPress(400));
  TEST_ASSERT_FALSE(d.onPress(500));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_needs_three_frames);
  RUN_TEST(test_low_conf_resets);
  RUN_TEST(test_cooldown);
  RUN_TEST(test_priority_tangga_first);
  RUN_TEST(test_force_scan_pick);
  RUN_TEST(test_position);
  RUN_TEST(test_debounce);
  return UNITY_END();
}
