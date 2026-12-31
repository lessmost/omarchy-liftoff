#include "../Touch.hpp"
#include <cstdio>
#include <tuple>

static int bad = 0, n = 0;
#define OK(x) do { ++n; if (!(x)) { ++bad; std::printf("FAIL %s:%d %s", __FILE__, __LINE__, #x); std::puts(""); } } while (0)

using D = STouchDecision;

static CTouch make() {
    CTouch t;
    t.setScreen(952, 1520);
    return t;
}

static bool fired(const D& d, eGesture g) {
    return d.fired && *d.fired == g;
}

// Fingers land 10 ms apart around the middle, then all move by (dx, dy) in four steps.
// Returns the decision that fired, or the last one. Fingers stay down.
static D swipe(CTouch& t, int fingers, double dx, double dy, uint32_t start = 1000) {
    for (int i = 0; i < fingers; ++i)
        t.down(i, 300 + 100 * i, 700, start + 10 * i);
    D last, hit;
    for (int step = 1; step <= 4; ++step)
        for (int i = 0; i < fingers; ++i) {
            last = t.motion(i, 300 + 100 * i + dx * step / 4, 700 + dy * step / 4, start + 200 + step * 10 + i);
            if (last.fired)
                hit = last;
        }
    return hit.fired ? hit : last;
}

// Lift fingers and return the decision that fired (if any), else the last one.
static D lift(CTouch& t, int fingers, uint32_t time = 5000) {
    D last, hit;
    for (int i = 0; i < fingers; ++i) {
        last = t.up(i, time + i);
        if (last.fired)
            hit = last;
    }
    return hit.fired ? hit : last;
}

int main() {
    { // one_and_two_fingers_pass, at the edges too: the bar and the dock keep their touches
        auto t = make();
        OK(t.down(0, 476, 5, 1).kind == D::PASS);
        OK(t.motion(0, 476, 200, 2).kind == D::PASS);
        OK(t.up(0, 3).kind == D::PASS);
        OK(t.down(0, 476, 1515, 4).kind == D::PASS);
        OK(t.motion(0, 476, 1300, 5).kind == D::PASS);
        OK(t.up(0, 6).kind == D::PASS);
        OK(t.down(0, 5, 700, 7).kind == D::PASS);
        OK(t.motion(0, 200, 700, 8).kind == D::PASS && !t.motion(0, 300, 700, 9).fired);
        OK(t.up(0, 10).kind == D::PASS);
        auto d = swipe(t, 2, 0, -200, 20);
        OK(d.kind == D::PASS && !d.fired && !d.overviewMessage);
        lift(t, 2);
    }
    { // third_finger_is_claimed
        auto t = make();
        OK(t.down(0, 300, 700, 1).kind == D::PASS);
        OK(t.down(1, 400, 700, 2).kind == D::PASS);
        OK(t.down(2, 500, 700, 3).kind == D::CLAIM);
        OK(t.motion(0, 300, 695, 10).kind == D::CLAIM); // small moves: claimed, nothing yet
        OK(!t.motion(1, 400, 695, 11).overviewMessage);
        lift(t, 3);
    }
    { // three_up_messages: begin with a cancel for the app, deltas of the average, end on the last lift
        auto t = make();
        for (int i = 0; i < 3; ++i)
            t.down(i, 300 + 100 * i, 700, 1 + i);
        auto a = t.motion(0, 300, 640, 70); // average 20 up, mostly vertical, fingers settled
        OK(a.kind == D::CANCEL_APP && a.overviewMessage == "begin" && !a.fired);
        auto b = t.motion(1, 400, 640, 71); // average 40 up since the fingers landed
        OK(b.kind == D::CLAIM && b.overviewMessage == "update,40.000,71");
        auto c = t.motion(2, 500, 640, 72);
        OK(c.overviewMessage == "update,20.000,72");
        OK(t.up(0, 20).kind == D::CLAIM);
        OK(t.up(1, 21).kind == D::CLAIM);
        auto e = t.up(2, 22);
        OK(e.kind == D::CLAIM && e.overviewMessage == "end,0,22");
    }
    { // three_up_lifting_one_finger_does_not_jump
        auto t = make();
        for (int i = 0; i < 3; ++i)
            t.down(i, 300 + 100 * i, 700, 1 + i);
        t.motion(0, 300, 600, 70); // begin
        t.motion(1, 400, 700, 71);
        t.up(0, 72); // the other two average 700: that is no movement
        auto d = t.motion(1, 400, 690, 73);
        OK(d.overviewMessage == "update,5.000,73");
        lift(t, 3, 20);
    }
    { // sideways_start_does_not_stream
        auto t = make();
        auto d = swipe(t, 3, 70, -30);
        OK(fired(d, eGesture::THREE_RIGHT) && d.kind == D::CANCEL_APP && !d.overviewMessage);
        lift(t, 3);
    }
    { // three_down_left_right
        auto t = make();
        auto d = swipe(t, 3, 0, 70);
        OK(fired(d, eGesture::THREE_DOWN) && d.kind == D::CANCEL_APP);
        lift(t, 3);
        OK(fired(swipe(t, 3, -70, 0, 6000), eGesture::THREE_LEFT));
        lift(t, 3, 7000);
        OK(fired(swipe(t, 3, 70, 0, 8000), eGesture::THREE_RIGHT));
        lift(t, 3, 9000);
    }
    { // four_fingers_all_directions (4:down arms with TICK and commits DOUBLE on lift)
        auto t = make();
        auto armed = swipe(t, 4, 0, 70);
        OK(!armed.fired && armed.kind == D::CLAIM);
        auto committed = lift(t, 4, 1300);
        OK(fired(committed, eGesture::FOUR_DOWN) && committed.haptic == eHaptic::DOUBLE);
        auto l = swipe(t, 4, -70, 0, 6000);
        OK(fired(l, eGesture::FOUR_LEFT) && l.haptic == eHaptic::TICK);
        lift(t, 4, 7000);
        auto r = swipe(t, 4, 70, 0, 8000);
        OK(fired(r, eGesture::FOUR_RIGHT) && r.haptic == eHaptic::TICK);
        lift(t, 4, 9000);
        auto d = swipe(t, 4, 0, -70, 10000);
        OK(fired(d, eGesture::FOUR_UP) && !d.overviewMessage && d.haptic == eHaptic::TICK);
        lift(t, 4, 11000);
    }
    { // fires_once_then_claims_until_all_up
        auto t = make();
        OK(fired(swipe(t, 3, 0, 70), eGesture::THREE_DOWN));
        auto d = t.motion(0, 300, 900, 2000);
        OK(d.kind == D::CLAIM && !d.fired);
        lift(t, 3);
        OK(t.down(0, 476, 700, 6000).kind == D::PASS);
        t.up(0, 6001);
    }
    { // late_third_finger_is_not_a_gesture
        auto t = make();
        t.down(0, 300, 700, 1000);
        t.down(1, 400, 700, 1010);
        OK(t.down(2, 500, 700, 1300).kind == D::PASS);
        D d;
        for (int step = 1; step <= 4; ++step)
            for (int i = 0; i < 3; ++i) {
                d = t.motion(i, 300 + 100 * i, 700 + 20 * step, 1400 + step);
                OK(d.kind == D::PASS && !d.fired);
            }
        lift(t, 3);
    }
    { // overview_open_three_down_streams_close_others_silent
        auto t = make();
        t.setOverviewOpen(true);
        auto u = swipe(t, 3, 0, -70);
        OK(!u.fired && !u.overviewMessage);
        lift(t, 3);
        OK(!swipe(t, 3, -70, 0, 6000).fired);
        lift(t, 3, 7000);
        auto fd = swipe(t, 4, 0, 70, 8000);
        OK(!fd.fired && !fd.overviewMessage);
        OK(!lift(t, 4, 9000).fired);
        // Three fingers straight down streams overview closed (begin -> negative updates -> end,0)
        bool sawBegin = false, sawNegUpdate = false, sawTick = false, anyFired = false;
        for (int i = 0; i < 3; ++i)
            t.down(i, 300 + 100 * i, 700, 10000 + i);
        for (int step = 1; step <= 4; ++step)
            for (int i = 0; i < 3; ++i) {
                auto c = t.motion(i, 300 + 100 * i, 700 + 80 * step / 4, 10020 + step * 10 + i);
                if (c.overviewMessage == "begin") {
                    sawBegin = true;
                    sawTick  = c.haptic == eHaptic::TICK;
                }
                if (c.overviewMessage && c.overviewMessage->starts_with("update,-"))
                    sawNegUpdate = true;
                anyFired = anyFired || c.fired.has_value();
            }
        OK(sawBegin && sawNegUpdate && sawTick && !anyFired);
        auto endD = lift(t, 3, 11000);
        OK(endD.overviewMessage == "end,0,11002" && !endD.fired);
        // Diagonal three-down in overview does not stream (stays silent + cancels app)
        bool diagStreamed = false;
        for (int i = 0; i < 3; ++i)
            t.down(i, 300 + 100 * i, 700, 11500 + i);
        for (int step = 1; step <= 4; ++step)
            for (int i = 0; i < 3; ++i)
                if (t.motion(i, 300 + 100 * i + 60 * step / 4, 700 + 70 * step / 4, 11520 + step * 10 + i).overviewMessage)
                    diagStreamed = true;
        OK(!diagStreamed);
        lift(t, 3, 11900);
        t.setOverviewOpen(false);
        OK(fired(swipe(t, 3, -70, 0, 12000), eGesture::THREE_LEFT));
        lift(t, 3, 13000);
    }
    { // device_cancel_resets
        auto t = make();
        for (int i = 0; i < 3; ++i)
            t.down(i, 300 + 100 * i, 700, 1 + i);
        t.motion(0, 300, 600, 70); // streaming
        auto c = t.cancel();
        OK(c.kind == D::PASS && c.overviewMessage == "end,1,0");
        OK(t.down(0, 476, 700, 20).kind == D::PASS);
        OK(t.up(0, 21).kind == D::PASS);
        OK(!t.cancel().overviewMessage);
    }
    { // three_up_waits_for_a_fourth_finger: no early lock before the fingers settle
        auto t = make();
        for (int i = 0; i < 3; ++i)
            t.down(i, 300 + 100 * i, 700, 1000 + i);
        for (int i = 0; i < 3; ++i)
            OK(!t.motion(i, 300 + 100 * i, 670, 1020 + i).overviewMessage); // 30 up, 20 ms in
        t.down(3, 600, 700, 1040); // the fourth lands
        D d, hit;
        for (int step = 1; step <= 4; ++step)
            for (int i = 0; i < 4; ++i) {
                d = t.motion(i, 300 + 100 * i, 670 - 25 * step, 1100 + step * 10 + i);
                if (d.fired)
                    hit = d;
                OK(!d.overviewMessage);
            }
        OK(fired(hit, eGesture::FOUR_UP));
        lift(t, 4);
    }
    { // three_up_still_follows_without_a_fourth: after the settle time the early lock applies
        auto t = make();
        for (int i = 0; i < 3; ++i)
            t.down(i, 300 + 100 * i, 700, 1000 + i);
        OK(!t.motion(0, 300, 640, 1020).overviewMessage); // too early
        auto d = t.motion(1, 400, 700, 1070);              // average still 20 up, now settled
        OK(d.overviewMessage == "begin");
        lift(t, 3);
    }
    { // four_fingers_count_even_if_one_lifts_early
        auto t = make();
        for (int i = 0; i < 4; ++i)
            t.down(i, 300 + 100 * i, 700, 1000 + i);
        for (int i = 0; i < 4; ++i)
            t.motion(i, 300 + 100 * i, 720, 1100 + i);
        t.up(3, 1110); // one finger leaves before the swipe is decided
        bool armedTick = false;
        for (int step = 2; step <= 4; ++step)
            for (int i = 0; i < 3; ++i) {
                auto d = t.motion(i, 300 + 100 * i, 700 + 20 * step, 1120 + step * 10 + i);
                if (d.haptic == eHaptic::TICK)
                    armedTick = true;
                OK(!d.fired); // 4:down waits for release
            }
        OK(armedTick);
        auto hit = lift(t, 3, 1200);
        OK(fired(hit, eGesture::FOUR_DOWN) && hit.haptic == eHaptic::DOUBLE);
    }
    { // routing: what Hyprland drops, so the app never gets a stuck or a half touch
        CAppTouches a;
        OK(!a.drop(D::PASS, 0, true, false));    // a tap lands in the app
        OK(!a.drop(D::PASS, 0, false, false));
        OK(!a.drop(D::PASS, 1, true, false));    // second finger too
        OK(a.drop(D::CLAIM, 2, true, false));    // the third is ours
        OK(a.drop(D::CLAIM, 0, false, false));   // and so are the moves from then on
        OK(!a.drop(D::CLAIM, 0, false, true));   // but a finger the app saw land gets its lift
        OK(!a.cancelNeeded());
        OK(a.drop(D::CLAIM, 2, false, true));    // ours stays ours
        OK(!a.drop(D::PASS, 5, true, false));
        OK(a.drop(D::CANCEL_APP, 5, false, false));
        OK(a.cancelNeeded());                    // the app's touch is cancelled once
        OK(!a.cancelNeeded());
        OK(a.drop(D::CANCEL_APP, 5, false, false));
        OK(!a.cancelNeeded());                   // repeated CANCEL_APP for same live fingers does not re-cancel
        OK(!a.drop(D::PASS, 6, true, false));    // a new live finger lands while 5 is still held (e.g. resting thumb)
        OK(a.drop(D::CANCEL_APP, 6, false, false));
        OK(a.cancelNeeded());                    // new uncancelled live finger gets its own cancel
        // Hyprland itself must see every finger it saw land lift, even after the
        // app's touches were cancelled, or it keeps sending touches to that window
        OK(!a.drop(D::CLAIM, 5, false, true));
        OK(!a.drop(D::CLAIM, 6, false, true));
        OK(!a.drop(D::CLAIM, 1, false, true));    // the second finger from the start, too
        OK(!a.drop(D::PASS, 8, true, false));    // all lifted: the next gesture may cancel again
        OK(a.drop(D::CANCEL_APP, 8, false, false));
        OK(a.cancelNeeded());
        a.reset();
        OK(!a.drop(D::PASS, 7, true, false));
    }
    { // five_fingers_do_nothing: a palm sliding must not close a window
        auto t = make();
        auto d = swipe(t, 5, 0, 70);
        OK(!d.fired && !d.overviewMessage);
        lift(t, 5);
        d = swipe(t, 5, 70, 0, 6000);
        OK(!d.fired);
        lift(t, 5, 7000);
    }
    { // routing_a_dropped_down_keeps_its_motion_and_lift_from_hyprland
        CAppTouches a;
        OK(a.drop(D::CLAIM, 4, true, false));   // a finger landing late in a gesture
        OK(a.drop(D::PASS, 4, false, false));   // the recognizer has forgotten it: still dropped
        OK(a.drop(D::PASS, 4, false, true));    // and its lift
        OK(!a.drop(D::PASS, 4, true, false));   // the id lands again: a new touch for the app
        OK(!a.drop(D::PASS, 4, false, true));
    }
    { // locked_nothing_fires: with the session locked every touch goes to the lock screen
        auto t = make();
        OK(!t.setLocked(true).overviewMessage);
        for (auto [f, dx, dy] : {std::tuple{3, 0, 70}, {3, 0, -70}, {3, -70, 0}, {4, 0, 70}, {4, 0, -70}, {4, 70, 0}}) {
            D last;
            for (int i = 0; i < f; ++i)
                OK(t.down(i, 300 + 100 * i, 700, 1000 + i).kind == D::PASS);
            for (int step = 1; step <= 4; ++step)
                for (int i = 0; i < f; ++i) {
                    last = t.motion(i, 300 + 100 * i + dx * step / 4, 700 + dy * step / 4, 1200 + step * 10 + i);
                    OK(last.kind == D::PASS && !last.fired && !last.overviewMessage);
                }
            for (int i = 0; i < f; ++i)
                OK(t.up(i, 2000 + i).kind == D::PASS);
        }
    }
    { // locking_mid_stream_ends_the_overview_once
        auto t = make();
        for (int i = 0; i < 3; ++i)
            t.down(i, 300 + 100 * i, 700, 1 + i);
        OK(t.motion(0, 300, 640, 70).overviewMessage == "begin");
        auto l = t.setLocked(true);
        OK(l.overviewMessage == "end,1,0" && !l.fired);
        OK(!t.setLocked(true).overviewMessage); // already locked: nothing more
        auto m = t.motion(1, 400, 600, 80);
        OK(m.kind == D::PASS && !m.overviewMessage);
        OK(t.up(0, 90).kind == D::PASS && !t.up(1, 91).overviewMessage && t.up(2, 92).kind == D::PASS);
    }
    { // locking_mid_gesture_forgets_it_and_unlocking_starts_clean
        auto t = make();
        for (int i = 0; i < 3; ++i)
            t.down(i, 300 + 100 * i, 700, 1000 + i); // claimed, nothing decided yet
        t.setLocked(true);
        auto d = t.motion(0, 300, 800, 1100);
        OK(d.kind == D::PASS && !d.fired);
        t.setLocked(false);
        OK(t.up(0, 1200).kind == D::PASS); // fingers from before are not ours any more
        lift(t, 3, 1300);
        OK(fired(swipe(t, 3, 0, 70, 5000), eGesture::THREE_DOWN));
        lift(t, 3, 6000);
    }
    { // routing_keeps_a_claimed_finger_whole_across_the_lock
        CAppTouches a;
        OK(a.drop(D::CLAIM, 2, true, false));  // the third finger was ours before the lock
        OK(a.drop(D::PASS, 2, false, false));  // locked: the recognizer passes, Hyprland still never saw it land
        OK(a.drop(D::PASS, 2, false, true));
    }
    { // gesture_names_parse
        OK(gestureFromName("3:down") == eGesture::THREE_DOWN);
        OK(gestureFromName("3:left") == eGesture::THREE_LEFT);
        OK(gestureFromName("3:right") == eGesture::THREE_RIGHT);
        OK(gestureFromName("4:up") == eGesture::FOUR_UP);
        OK(gestureFromName("4:down") == eGesture::FOUR_DOWN);
        OK(gestureFromName("4:left") == eGesture::FOUR_LEFT);
        OK(gestureFromName("4:right") == eGesture::FOUR_RIGHT);
        OK(!gestureFromName("3:up")); // always the overview
        OK(!gestureFromName("edge:top:down") && !gestureFromName("edge:bottom:up") && !gestureFromName(""));
    }
    { // nothing unexpected throws or sticks: up and motion for unknown ids, a huge id
        auto t = make();
        OK(t.up(7, 1).kind == D::PASS);
        OK(t.motion(7, 1, 1, 2).kind == D::PASS);
        OK(t.down(2147483647, 476, 700, 3).kind == D::PASS);
        OK(t.up(2147483647, 4).kind == D::PASS);
    }
    { // maps_transform_0: pos is normalized in the picture as shown, corners map to corners of 952x1520
        OK((toLogical(0, 0, 0, 952, 1520) == std::pair<double, double>{0, 0}));
        OK((toLogical(1, 0, 0, 952, 1520) == std::pair<double, double>{952, 0}));
        OK((toLogical(0, 1, 0, 952, 1520) == std::pair<double, double>{0, 1520}));
        OK((toLogical(1, 1, 0, 952, 1520) == std::pair<double, double>{952, 1520}));
        OK((toLogical(0.5, 0.25, 0, 952, 1520) == std::pair<double, double>{476, 380}));
    }
    { // maps_transform_1: Hyprland already rotated pos, so the same formula on 1520x952
        OK((toLogical(0, 0, 1, 1520, 952) == std::pair<double, double>{0, 0}));
        OK((toLogical(1, 0, 1, 1520, 952) == std::pair<double, double>{1520, 0}));
        OK((toLogical(0, 1, 1, 1520, 952) == std::pair<double, double>{0, 952}));
        OK((toLogical(1, 1, 1, 1520, 952) == std::pair<double, double>{1520, 952}));
    }
    { // maps_transform_2_3: by symmetry, no rotation math for any transform
        OK((toLogical(0.25, 0.75, 2, 952, 1520) == std::pair<double, double>{238, 1140}));
        OK((toLogical(0.25, 0.75, 3, 1520, 952) == std::pair<double, double>{380, 714}));
    }
    { // out-of-range input is clamped to the picture
        OK((toLogical(-0.1, 1.2, 0, 952, 1520) == std::pair<double, double>{0, 1520}));
    }
    { // four_down_pull_back_cancels_close: pulling back below threshold or reversing upward cancels
        auto t = make();
        for (int i = 0; i < 4; ++i)
            t.down(i, 300 + 100 * i, 700, 1000 + i);
        bool sawArmTick = false;
        for (int step = 1; step <= 4; ++step)
            for (int i = 0; i < 4; ++i) {
                auto d = t.motion(i, 300 + 100 * i, 700 + 20 * step, 1050 + step * 10 + i);
                if (d.kind == D::CANCEL_APP && d.haptic == eHaptic::TICK)
                    sawArmTick = true;
                OK(!d.fired);
            }
        OK(sawArmTick);
        // Pull back up to dy=20 before lifting
        for (int i = 0; i < 4; ++i)
            t.motion(i, 300 + 100 * i, 720, 1130 + i);
        auto r = lift(t, 4, 1150);
        OK(!r.fired && !r.haptic);

        // Second case: still at dy=65 (>60) but reversing rapidly upward (vy < -120 px/s) -> cancels
        for (int i = 0; i < 4; ++i)
            t.down(i, 300 + 100 * i, 700, 2000 + i);
        for (int step = 1; step <= 5; ++step)
            for (int i = 0; i < 4; ++i)
                t.motion(i, 300 + 100 * i, 700 + 20 * step, 2040 + step * 10 + i); // down to dy=100
        for (int step = 1; step <= 3; ++step)
            for (int i = 0; i < 4; ++i)
                t.motion(i, 300 + 100 * i, 800 - 12 * step, 2100 + step * 15 + i); // reversing upward to dy=64
        auto r2 = lift(t, 4, 2160);
        OK(!r2.fired && !r2.haptic);
    }
    { // edge_right_middle_fires_and_respects_guards
        auto t = make();
        t.setEdgeZoneEnabled(eEdgeZone::RIGHT_MIDDLE, true);
        // Single finger lands in right.middle (x=945, y=760 on 952x1520) -> PASS
        OK(t.down(0, 945, 760, 1000).kind == D::PASS);
        OK(t.motion(0, 925, 760, 1010).kind == D::PASS); // 20px inward < 45px
        auto hit = t.motion(0, 895, 760, 1020);          // 50px inward >= 45px
        OK(hit.kind == D::CANCEL_APP && hit.edgeFired == eEdgeZone::RIGHT_MIDDLE && hit.haptic == eHaptic::TICK);
        auto after = t.motion(0, 860, 760, 1030);
        OK(after.kind == D::CLAIM && !after.edgeFired && !after.haptic);
        OK(t.up(0, 1040).kind == D::PASS);

        // Vertical scrollbar drag along right edge stays PASS and never fires
        OK(t.down(1, 945, 760, 2000).kind == D::PASS);
        for (int step = 1; step <= 5; ++step) {
            auto m = t.motion(1, 945 - 3 * step, 760 + 25 * step, 2000 + step * 10);
            OK(m.kind == D::PASS && !m.edgeFired);
        }
        OK(t.up(1, 2100).kind == D::PASS);

        // Touch landing inside wvkbd layer (blockedByOsk=true) never fires
        OK(t.down(2, 945, 760, 3000, true).kind == D::PASS);
        auto osk = t.motion(2, 880, 760, 3020);
        OK(osk.kind == D::PASS && !osk.edgeFired);
        t.up(2, 3030);

        // Unbound edge zone (right.bottom) never fires
        OK(t.down(3, 945, 1400, 4000).kind == D::PASS);
        OK(t.motion(3, 880, 1400, 4020).kind == D::PASS);
        t.up(3, 4030);

        // Overview open or locked disables edge gestures
        t.setOverviewOpen(true);
        OK(t.down(4, 945, 760, 5000).kind == D::PASS);
        OK(!t.motion(4, 880, 760, 5020).edgeFired);
        t.up(4, 5030);
        t.setOverviewOpen(false);
        t.setLocked(true);
        OK(t.down(5, 945, 760, 6000).kind == D::PASS);
        OK(!t.motion(5, 880, 760, 6020).edgeFired);
        t.up(5, 6030);
        t.setLocked(false);
    }
    { // edge_second_finger_aborts_candidate_so_multi_finger_wins
        auto t = make();
        t.setEdgeZoneEnabled(eEdgeZone::RIGHT_MIDDLE, true);
        OK(t.down(0, 945, 760, 1000).kind == D::PASS);
        OK(t.down(1, 700, 760, 1010).kind == D::PASS);
        OK(t.down(2, 500, 760, 1020).kind == D::CLAIM);
        D hit;
        for (int step = 1; step <= 4; ++step)
            for (int i = 0; i < 3; ++i) {
                auto d = t.motion(i, (i == 0 ? 945 : i == 1 ? 700 : 500) - 20 * step, 760, 1050 + step * 10 + i);
                OK(!d.edgeFired);
                if (d.fired)
                    hit = d;
            }
        OK(fired(hit, eGesture::THREE_LEFT));
        lift(t, 3, 1200);
    }
    { // resting_bezel_thumb_does_not_block_three_finger_or_edge
        auto t = make();
        t.setEdgeZoneEnabled(eEdgeZone::RIGHT_MIDDLE, true);
        // Left thumb rests quietly on left bezel (id=9)
        OK(t.down(9, 8, 800, 1000).kind == D::PASS);
        OK(t.motion(9, 10, 802, 1200).kind == D::PASS); // tiny 3px micro-jitter

        // 5 seconds later, right hand does a 3-finger swipe left while thumb stays resting
        for (int i = 0; i < 3; ++i)
            t.down(i, 400 + 80 * i, 700, 6000 + 10 * i);
        D hit;
        for (int step = 1; step <= 4; ++step)
            for (int i = 0; i < 3; ++i) {
                auto d = t.motion(i, 400 + 80 * i - 20 * step, 700, 6100 + step * 10 + i);
                if (d.fired)
                    hit = d;
            }
        OK(fired(hit, eGesture::THREE_LEFT));
        lift(t, 3, 6200);

        // Immediately after, right thumb swipes right.middle while left thumb STILL rests!
        OK(t.down(5, 945, 760, 7000).kind == D::PASS);
        auto edgeHit = t.motion(5, 890, 760, 7020);
        OK(edgeHit.kind == D::CANCEL_APP && edgeHit.edgeFired == eEdgeZone::RIGHT_MIDDLE);
        t.up(5, 7040);
        t.up(9, 7100);
    }
    { // velocity_tracker_and_edge_names
        CVelocityTracker v(100);
        for (uint32_t i = 0; i < 10; ++i)
            v.push(1000 + i * 10, static_cast<double>(i) * 5.0); // 500 px/s
        OK(std::abs(v.velocity() - 500.0) < 1.0);
        // Single jittery sample does not flip sign or dominate
        CVelocityTracker v2(100);
        for (uint32_t i = 0; i < 10; ++i)
            v2.push(1000 + i * 10, 100.0);
        v2.push(1100, 102.0);
        OK(std::abs(v2.velocity()) < 50.0);

        OK(edgeZoneFromName("edge:right.middle") == eEdgeZone::RIGHT_MIDDLE);
        OK(edgeZoneFromName("edge:right.bottom") == eEdgeZone::RIGHT_BOTTOM);
        OK(edgeZoneFromName("edge:top.left") == eEdgeZone::TOP_LEFT);
        OK(edgeZoneFromName("edge:bottom.right") == eEdgeZone::BOTTOM_RIGHT);
        OK(!edgeZoneFromName("edge:invalid") && !edgeZoneFromName("3:down"));
    }
    { // regression_1_dropped_third_finger_deciding_motion_still_sends_cancel
        auto        t = make();
        CAppTouches a;
        int         cancels = 0, fires = 0;
        auto        feed    = [&](const D& d, int32_t id, bool isDown, bool isUp) {
            a.drop(d.kind, id, isDown, isUp);
            if (a.cancelNeeded())
                ++cancels;
            if (d.fired)
                ++fires;
        };
        feed(t.down(0, 400, 700, 1000), 0, true, false);
        feed(t.down(1, 500, 700, 1010), 1, true, false);
        feed(t.down(2, 600, 700, 1020), 2, true, false); // dropped by CAppTouches
        // Move fingers 0 & 1 halfway, then let dropped finger 2 make the deciding motion
        feed(t.motion(0, 350, 700, 1050), 0, false, false);
        feed(t.motion(1, 450, 700, 1055), 1, false, false);
        feed(t.motion(2, 510, 700, 1060), 2, false, false); // avg dx = (-50-50-90)/3 = -63.3 <= -60
        OK(fires == 1 && cancels == 1);
        for (int i = 0; i < 3; ++i)
            feed(t.up(i, 1100 + i), i, false, true);
    }
    { // regression_2_resting_thumb_two_gestures_both_send_cancel
        auto        t = make();
        CAppTouches a;
        int         cancels = 0, fires = 0;
        auto        feed    = [&](const D& d, int32_t id, bool isDown, bool isUp) {
            a.drop(d.kind, id, isDown, isUp);
            if (a.cancelNeeded())
                ++cancels;
            if (d.fired)
                ++fires;
        };
        // Resting left thumb stays down across two consecutive 3-finger gestures
        feed(t.down(9, 8, 800, 1000), 9, true, false);
        for (int g = 0; g < 2; ++g) {
            const uint32_t base = 5000 + g * 2000;
            for (int i = 0; i < 3; ++i)
                feed(t.down(i, 400 + 80 * i, 700, base + 10 * i), i, true, false);
            for (int step = 1; step <= 4; ++step)
                for (int i = 0; i < 3; ++i)
                    feed(t.motion(i, 400 + 80 * i - 20 * step, 700, base + 100 + step * 10 + i), i, false, false);
            for (int i = 0; i < 3; ++i)
                feed(t.up(i, base + 300 + i), i, false, true);
        }
        OK(fires == 2 && cancels == 2);
        feed(t.up(9, 9500), 9, false, true);
    }
    { // regression_3_resting_thumb_recovers_from_passthrough
        auto t = make();
        t.down(9, 8, 800, 1000); // resting left thumb
        // Two fingers down, late 3rd finger enters MODE_PASSTHROUGH, then all 3 lift
        t.down(0, 400, 700, 3000);
        t.down(1, 500, 700, 3010);
        t.down(2, 600, 700, 3300); // > 150ms -> MODE_PASSTHROUGH
        lift(t, 3, 3500);
        // Next 3-finger swipe must still work while thumb 9 stays on bezel
        for (int i = 0; i < 3; ++i)
            t.down(i, 400 + 80 * i, 700, 5000 + 10 * i);
        D hit;
        for (int step = 1; step <= 4; ++step)
            for (int i = 0; i < 3; ++i)
                if (auto d = t.motion(i, 400 + 80 * i - 20 * step, 700, 5100 + step * 10 + i); d.fired)
                    hit = d;
        OK(fired(hit, eGesture::THREE_LEFT));
        lift(t, 3, 5300);
        t.up(9, 5400);
    }
    { // regression_4_resting_thumb_moving_mid_multi_does_not_hijack_overview_or_pass_to_app
        auto t = make();
        t.down(9, 8, 800, 1000); // resting left thumb
        for (int i = 0; i < 3; ++i)
            t.down(i, 300 + 100 * i, 700, 5000 + i);
        OK(t.motion(0, 300, 640, 5070).overviewMessage == "begin");
        // Resting thumb shifts 25px while overview is streaming: must be CLAIMed and must NOT prevent end
        auto tm = t.motion(9, 33, 800, 5080);
        OK(tm.kind == D::CLAIM && !tm.overviewMessage);
        // Lifting the 3 active fingers must end the overview immediately even though thumb 9 is still down
        auto endD = lift(t, 3, 5100);
        OK(endD.overviewMessage == "end,0,5102");
        t.up(9, 5200);
    }
    { // regression_5_held_thumb_on_edge_zone_does_not_fire_when_repositioned_later
        auto t = make();
        t.setEdgeZoneEnabled(eEdgeZone::RIGHT_MIDDLE, true);
        OK(t.down(0, 945, 760, 1000).kind == D::PASS);
        // Thumb rests quietly for 4 seconds, then slides inward 60px -> must NOT fire edge gesture
        OK(t.motion(0, 943, 760, 2000).kind == D::PASS);
        auto m = t.motion(0, 885, 760, 5000);
        OK(m.kind == D::PASS && !m.edgeFired);
        t.up(0, 5100);
    }
    { // regression_6_four_down_pause_after_tiny_pullback_commits
        auto t = make();
        for (int i = 0; i < 4; ++i)
            t.down(i, 300 + 100 * i, 700, 1000 + i);
        for (int step = 1; step <= 4; ++step)
            for (int i = 0; i < 4; ++i)
                t.motion(i, 300 + 100 * i, 700 + 20 * step, 1050 + step * 10 + i); // dy = 80
        // Tiny 8px tremor upward (< 25px pullback) then pause 100ms before lifting -> commits!
        for (int i = 0; i < 4; ++i)
            t.motion(i, 300 + 100 * i, 772, 1110 + i); // dy = 72
        auto committed = lift(t, 4, 1250);
        OK(fired(committed, eGesture::FOUR_DOWN) && committed.haptic == eHaptic::DOUBLE);
    }
    std::printf("%d checks, %d failed", n, bad);
    std::puts("");
    return bad != 0;
}
