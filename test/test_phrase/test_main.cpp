#include <string.h>
#include <unity.h>

#include <initializer_list>

#include "phrase.h"

using namespace ts;

void setUp() {}
void tearDown() {}

static void assertClips(const Phrase& p, std::initializer_list<const char*> want) {
  TEST_ASSERT_EQUAL_UINT32(want.size(), p.count);
  size_t i = 0;
  for (const char* w : want) TEST_ASSERT_EQUAL_STRING(w, p.clips[i++]);
}

static bool inClipList(const char* c) {
  for (size_t i = 0; i < kAllClipsCount; i++)
    if (strcmp(kAllClips[i], c) == 0) return true;
  return false;
}

static void assertAllKnown(const Phrase& p) {
  for (size_t i = 0; i < p.count; i++) TEST_ASSERT_TRUE_MESSAGE(inClipList(p.clips[i]), p.clips[i]);
}

void test_announce_orang_kiri() { assertClips(announcePhrase(Label::Orang, Position::Kiri), {"orang", "kiri"}); }

void test_obstacle_is_halangan() {
  assertClips(announcePhrase(Label::Obstacle, Position::Depan), {"halangan", "depan"});
  assertClips(announcePhrase(Label::Tangga, Position::Kanan), {"tangga", "kanan"});
}

void test_force_scan_with_distance() {
  Detection d{Label::Orang, 0.8f, 0.5f};
  assertClips(forceScanPhrase(&d, 1.2f), {"orang", "depan", "n1", "koma", "n2", "meter"});
}

void test_force_scan_nothing() { assertClips(forceScanPhrase(nullptr, 1.25f), {"tidak_ada", "n1", "koma", "n3", "meter"}); }

void test_force_scan_no_echo() { assertClips(forceScanPhrase(nullptr, -1.0f), {"tidak_ada", "jarak_tidak_terbaca"}); }

void test_distance_clamps() {
  Phrase p;
  appendDistance(p, 4.37f);
  assertClips(p, {"n4", "koma", "n0", "meter"});
  Phrase q;
  appendDistance(q, 0.04f);
  assertClips(q, {"n0", "koma", "n0", "meter"});
}

void test_all_outputs_in_clip_list() {
  TEST_ASSERT_EQUAL_UINT32(24, kAllClipsCount);
  Detection d{Label::Tangga, 0.9f, 0.9f};
  assertAllKnown(forceScanPhrase(&d, 3.96f));
  assertAllKnown(forceScanPhrase(nullptr, -1.0f));
  for (int l = 0; l < 3; l++)
    for (int pos = 0; pos < 3; pos++) assertAllKnown(announcePhrase((Label)l, (Position)pos));
  for (int i = 0; i <= 40; i++) {
    Phrase p;
    appendDistance(p, i / 10.0f);
    assertAllKnown(p);
  }
  TEST_ASSERT_TRUE(inClipList("siap"));
  TEST_ASSERT_TRUE(inClipList("sensor_error"));
  TEST_ASSERT_TRUE(inClipList("awas"));
  TEST_ASSERT_TRUE(inClipList("turunan"));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_announce_orang_kiri);
  RUN_TEST(test_obstacle_is_halangan);
  RUN_TEST(test_force_scan_with_distance);
  RUN_TEST(test_force_scan_nothing);
  RUN_TEST(test_force_scan_no_echo);
  RUN_TEST(test_distance_clamps);
  RUN_TEST(test_all_outputs_in_clip_list);
  return UNITY_END();
}
