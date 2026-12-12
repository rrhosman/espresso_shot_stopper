// PC-side check of the shot sequence and protocol helpers:
//   g++ -std=c++17 -Isrc test/test_shot.cpp -o /tmp/t && /tmp/t
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "bookoo.h"
#include "flow.h"
#include "idle_timer.h"
#include "learner.h"
#include "lag_profiles.h"
#include "shot.h"

static std::vector<std::string> ev;
static uint32_t T;
static void btn(bool p) { ev.push_back(std::to_string(T) + (p ? ":DOWN" : ":UP")); }
static void sc(ShotController::ScaleCmd c) { ev.push_back(std::to_string(T) + ":cmd" + std::to_string(c)); }
static const ShotConfig cfg = {10000, 250, 300, 90000, 0.0f, false};

static void dump(const char* name) { printf("%s:", name); for (auto& e : ev) printf(" %s", e.c_str()); printf("\n"); }

int main() {
    // User activity and an active shot both postpone sleep, including across wraparound.
    { IdleTimer idle; idle.activity(1000);
      assert(!idle.expired(300999, 300000, false));
      assert(idle.expired(301000, 300000, false));
      idle.activity(301000);
      assert(!idle.expired(601000, 300000, true));
      assert(!idle.expired(900999, 300000, false));
      assert(idle.expired(901000, 300000, false));
      idle.activity(0xFFFFFF00u);
      assert(!idle.expired(0x000000F3u, 500, false));
      assert(idle.expired(0x000000F4u, 500, false)); }

    // --- normal shot: weight rises 2 g/s after 12 s, target 36 g
    { ev.clear(); ShotController s(cfg, btn, sc); T = 1000; assert(s.start(T));
      for (T = 1000; T < 60000; T += 5) { float w = T > 13000 ? (T - 13000) * 0.002f : 0; s.tick(T, w, true, 36.0f); }
      dump("normal");
      std::vector<std::string> want = {"1000:DOWN","1000:cmd0","1000:cmd1","11000:UP","31000:DOWN","31000:cmd3","31250:UP"};
      assert(ev == want); assert(!s.active()); assert(s.lastReason() == ShotController::TARGET_REACHED); }
    // --- user stop during the 10 s hold
    { ev.clear(); ShotController s(cfg, btn, sc); T = 0; s.start(T);
      for (T = 0; T < 20000; T += 5) { if (T == 4000) s.stop(T); s.tick(T, 0, true, 36.0f); }
      dump("abort ");
      std::vector<std::string> want = {"0:DOWN","0:cmd0","0:cmd1","4000:UP","4300:DOWN","4300:cmd3","4550:UP"};
      assert(ev == want); assert(s.lastReason() == ShotController::USER_STOP); }
    // --- scale lost mid-shot, and timeout
    { ev.clear(); ShotController s(cfg, btn, sc); T = 0; s.start(T);
      for (T = 0; T < 30000; T += 5) s.tick(T, 1.0f, T < 15000, 36.0f);
      dump("lost  "); assert(ev.back() == "15250:UP"); assert(s.lastReason() == ShotController::SCALE_LOST); }
    { ev.clear(); ShotController s(cfg, btn, sc); T = 0; s.start(T);
      for (T = 0; T < 100000; T += 5) s.tick(T, 1.0f, true, 36.0f);
      dump("tmout "); assert(ev.back() == "90250:UP"); assert(s.lastReason() == ShotController::TIMEOUT); }
    // --- millis() wrap-around mid-shot
    { ev.clear(); ShotController s(cfg, btn, sc); uint32_t t0 = 0xFFFFF000u; T = t0; s.start(T);
      for (uint32_t i = 0; i < 40000; i += 5) { T = t0 + i; s.tick(T, i > 20000 ? 40.0f : 0, true, 36.0f); }
      assert(ev.size() == 7 && !s.active()); }

    // --- predictive stop: 2 g/s flow, 1.0 s lag -> stop decided at 34 g (36 - 2 x 1.0)
    { ev.clear(); ShotController s(cfg, btn, sc); s.setLagSeconds(1.0f); T = 1000; s.start(T);
      for (T = 1000; T < 60000; T += 5) {
          float w = T > 13000 ? (T - 13000) * 0.002f : 0, flow = T > 13000 ? 2.0f : 0;
          s.tick(T, w, true, 36.0f, flow); }
      dump("predict");
      assert(ev[4] == "30000:DOWN"); assert(s.lastReason() == ShotController::TARGET_REACHED);
      assert(fabsf(s.stopWeight() - 34.0f) < 0.01f && s.stopFlow() == 2.0f); }
    // --- a bump on the scale (huge flow reading) is capped at 5 g/s: no stop at 20 g
    { ev.clear(); ShotController s(cfg, btn, sc); s.setLagSeconds(1.0f); T = 0; s.start(T);
      T = 15000; s.tick(T, 20.0f, true, 36.0f, 500.0f);
      assert(s.state() == ShotController::BREWING); }

    // --- flow estimator: 2 g/s ramp sampled every 100 ms
    { FlowEstimator f; for (uint32_t t = 0; t <= 3000; t += 100) f.add(t, t * 0.002f);
      assert(fabsf(f.gramsPerSec(3000) - 2.0f) < 0.01f);
      FlowEstimator e; assert(e.gramsPerSec(1000) == 0.0f);          // no data
      e.add(0, 5.0f); e.add(100, 5.0f); assert(e.gramsPerSec(100) == 0.0f); }   // too few points

    // --- learner: stop decided at 34 g @ 2 g/s, settles at 35 g -> this shot's lag 0.5 s
    LearnerConfig lc = {0.0f, 2.0f, 0.3f, 0.5f, 0.15f, 2000, 8000, 3.0f};
    { OvershootLearner L(lc, 1.0f); L.begin(0, 34.0f, 2.0f, 36.0f);
      bool done = false;
      for (uint32_t t = 0; t <= 10000 && !done; t += 50) done = L.update(t, t < 500 ? 34.0f + t * 0.002f : 35.0f);
      assert(done && L.outcome() == OvershootLearner::LEARNED && L.hasFinal());
      assert(fabsf(L.finalWeight() - 35.0f) < 0.01f && fabsf(L.error() + 1.0f) < 0.01f);
      assert(fabsf(L.shotLag() - 0.5f) < 0.01f);
      assert(fabsf(L.lag() - 0.85f) < 0.01f); }                      // 1.0 + 0.3 x (0.5 - 1.0)
    // repeated shots converge on the true lag
    { OvershootLearner L(lc, 0.5f);
      for (int shot = 0; shot < 15; shot++) {
          L.begin(0, 34.0f, 2.0f, 36.0f);
          for (uint32_t t = 0; t <= 10000; t += 50) if (L.update(t, 36.0f)) break; }   // true lag 1.0 s
      assert(fabsf(L.lag() - 1.0f) < 0.01f); }
    // cup lifted while settling: rejected, nothing learned, no final weight
    { OvershootLearner L(lc, 0.5f); L.begin(0, 34.0f, 2.0f, 36.0f);
      assert(L.update(1000, -250.0f)); assert(L.outcome() == OvershootLearner::REJECTED);
      assert(!L.hasFinal() && L.lag() == 0.5f); }
    // flow too low to learn from: rejected but the final weight is still reported
    { OvershootLearner L(lc, 0.5f); L.begin(0, 34.0f, 0.1f, 36.0f);
      bool done = false;
      for (uint32_t t = 0; t <= 10000 && !done; t += 50) done = L.update(t, 34.2f);
      assert(L.outcome() == OvershootLearner::REJECTED && L.hasFinal() && L.lag() == 0.5f); }
    // learned lag is clamped
    { OvershootLearner L(lc, 0.5f); L.begin(0, 30.0f, 0.5f, 36.0f);
      for (uint32_t t = 0; t <= 10000; t += 50) if (L.update(t, 40.0f)) break;       // 10 g / 0.5 = 20 s
      assert(L.shotLag() == 2.0f && L.lag() <= 2.0f); }

    // --- single / double lag profiles
    { LagProfiles P(0.5f, 25.0f);
      assert(P.sizeFor(18.0f) == LagProfiles::SINGLE && P.sizeFor(25.0f) == LagProfiles::DOUBLE);
      assert(P.lagFor(LagProfiles::SINGLE) == 0.5f && P.lagFor(LagProfiles::DOUBLE) == 0.5f);
      P.set(LagProfiles::DOUBLE, 0.9f);                       // only doubles learned so far
      assert(P.lagFor(LagProfiles::SINGLE) == 0.9f);          // single borrows it
      P.set(LagProfiles::SINGLE, 0.6f);
      assert(P.lagFor(LagProfiles::SINGLE) == 0.6f && P.lagFor(LagProfiles::DOUBLE) == 0.9f);
      P.forgetAll();
      assert(P.lagFor(LagProfiles::DOUBLE) == 0.5f && !P.learned(LagProfiles::SINGLE)); }
    // the shot reports the target it stopped against
    { ShotController s(cfg, btn, sc); s.start(0);
      s.tick(20000, 40.0f, true, 36.0f); assert(s.targetAtStop() == 36.0f); }

    // --- protocol
    auto f = bookoo::makeCmd(bookoo::CMD_TIMER_START); assert(f.b[5] == 0x0D);
    f = bookoo::makeCmd(bookoo::CMD_TIMER_STOP);  assert(f.b[5] == 0x0C);
    f = bookoo::makeCmd(bookoo::CMD_TIMER_RESET); assert(f.b[5] == 0x0F);
    f = bookoo::makeCmd(bookoo::CMD_TARE);        assert(f.b[5] == 0x08);
    f = bookoo::makeCmd(bookoo::CMD_TARE_AND_START); assert(f.b[5] == 0x0E);
    f = bookoo::makeCmd(bookoo::CMD_SET_MODE, 1, 1); assert(f.b[5] == 0x05);
    f = bookoo::makeCmd(bookoo::CMD_SHUTDOWN);    assert(f.b[5] == 0x1C);   // 03 0A 15 00 00 1C per Bookoo doc
    uint8_t d[20] = {0x03,0x0B, 0x00,0x61,0xA8, 0x01, '+', 0x00,0x0E,0x10, '+', 0x00,0xC8, 87, 0,0,0,0,0, 0};
    for (int i = 0; i < 19; i++) d[19] ^= d[i];
    bookoo::Reading r; assert(bookoo::parseWeight(d, 20, r));
    assert(r.timerMs == 25000 && r.grams == 36.0f && r.flow == 2.0f && r.battery == 87);
    d[6] = '-'; d[19] ^= '+' ^ '-'; assert(bookoo::parseWeight(d, 20, r) && r.grams == -36.0f);
    d[19] ^= 1; assert(!bookoo::parseWeight(d, 20, r));
    puts("ALL OK");
}
