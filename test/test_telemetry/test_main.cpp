#include <string.h>
#include <unity.h>

#include "telemetry.h"

using namespace ts;

void setUp() {}
void tearDown() {}

static Telemetry base() {
  Telemetry t{};
  t.t = 12345;
  t.dist = 1.234f;
  t.floor = 2.0f;
  t.speed = 0.5f;
  t.hazard = Hazard::Obstacle;
  t.baseline = true;
  t.sensorFail = false;
  t.playing = PlayKind::PrioritySpeech;
  strcpy(t.lastPhrase, "orang kiri");
  t.buttonMs = 9000;
  t.model = true;
  t.inferMs = 210;
  t.fps = 4.5f;
  t.frameSeq = 77;
  t.nDets = 0;
  t.heap = 100000;
  t.psram = 3000000;
  t.clients = 1;
  t.loopMs = 41;
  t.reset = "poweron";
  return t;
}

static char buf[2048];

static void has(const char* needle) { TEST_ASSERT_NOT_NULL_MESSAGE(strstr(buf, needle), needle); }

void test_json_fields() {
  Telemetry t = base();
  size_t n = buildStatusJson(t, buf, sizeof buf);
  TEST_ASSERT_GREATER_THAN(0, n);
  TEST_ASSERT_EQUAL_UINT32(strlen(buf), n);
  TEST_ASSERT_EQUAL_CHAR('{', buf[0]);
  TEST_ASSERT_EQUAL_CHAR('}', buf[n - 1]);
  has("\"t\":12345");
  has("\"dist\":1.23");
  has("\"floor\":2.00");
  has("\"speed\":0.50");
  has("\"hazard\":\"obstacle\"");
  has("\"baseline\":true");
  has("\"sensorFail\":false");
  has("\"playing\":\"priority\"");
  has("\"lastPhrase\":\"orang kiri\"");
  has("\"buttonMs\":9000");
  has("\"model\":true");
  has("\"inferMs\":210");
  has("\"fps\":4.5");
  has("\"frameSeq\":77");
  has("\"heap\":100000");
  has("\"psram\":3000000");
  has("\"clients\":1");
  has("\"loopMs\":41");
  has("\"reset\":\"poweron\"");
}

void test_json_no_echo() {
  Telemetry t = base();
  t.dist = -1.0f;
  buildStatusJson(t, buf, sizeof buf);
  has("\"dist\":-1.00");
}

void test_json_dets() {
  Telemetry t = base();
  buildStatusJson(t, buf, sizeof buf);
  has("\"dets\":[]");
  t.dets[0] = Detection{Label::Orang, 0.82f, 0.15f, 0.1f, 0.2f, 0.1f, 0.3f};
  t.dets[1] = Detection{Label::Tangga, 0.71f, 0.5f, 0.4f, 0.5f, 0.2f, 0.25f};
  t.nDets = 2;
  buildStatusJson(t, buf, sizeof buf);
  has("\"dets\":[{\"label\":\"orang\",\"conf\":0.82,\"x\":0.100,\"y\":0.200,\"w\":0.100,\"h\":0.300},"
      "{\"label\":\"tangga\",\"conf\":0.71,\"x\":0.400,\"y\":0.500,\"w\":0.200,\"h\":0.250}]");
}

void test_json_caps_dets() {
  Telemetry t = base();
  t.nDets = 99;  // corrupt count must not read past the array
  for (size_t i = 0; i < kMaxTelemetryDets; i++) t.dets[i] = Detection{Label::Obstacle, 0.9f, 0.5f};
  TEST_ASSERT_GREATER_THAN(0, buildStatusJson(t, buf, sizeof buf));
}

void test_json_buffer_too_small() {
  Telemetry t = base();
  char small[50];
  TEST_ASSERT_EQUAL_UINT32(0, buildStatusJson(t, small, sizeof small));
}

void test_phrase_to_text() {
  Phrase p;
  p.add("orang");
  p.add("kiri");
  char out[32];
  phraseToText(p, out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("orang kiri", out);
  phraseToText(Phrase{}, out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("", out);
  char tiny[6];
  phraseToText(p, tiny, sizeof tiny);
  TEST_ASSERT_EQUAL_STRING("orang", tiny);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_json_fields);
  RUN_TEST(test_json_no_echo);
  RUN_TEST(test_json_dets);
  RUN_TEST(test_json_caps_dets);
  RUN_TEST(test_json_buffer_too_small);
  RUN_TEST(test_phrase_to_text);
  return UNITY_END();
}
