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

static void lift(CTouch& t, int fingers, uint32_t time = 5000) {
    for (int i = 0; i < fingers; ++i)
        t.up(i, time + i);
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
    { // four_fingers_all_directions
        auto t = make();
        OK(fired(swipe(t, 4, 0, 70), eGesture::FOUR_DOWN));
        lift(t, 4);
        OK(fired(swipe(t, 4, -70, 0, 6000), eGesture::FOUR_LEFT));
        lift(t, 4, 7000);
        OK(fired(swipe(t, 4, 70, 0, 8000), eGesture::FOUR_RIGHT));
        lift(t, 4, 9000);
        auto d = swipe(t, 4, 0, -70, 10000);
        OK(fired(d, eGesture::FOUR_UP) && !d.overviewMessage);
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
    { // overview_open_nothing_fires: the overview takes taps; three up does not stream
        auto t = make();
        t.setOverviewOpen(true);
        auto u = swipe(t, 3, 0, -70);
        OK(!u.fired && !u.overviewMessage);
        lift(t, 3);
        OK(!swipe(t, 3, -70, 0, 6000).fired);
        lift(t, 3, 7000);
        OK(!swipe(t, 4, 0, 70, 8000).fired);
        lift(t, 4, 9000);
        // a tap closes the overview; three down does nothing, and the overview
        // must not take the first fingers as a tap either
        bool cancelled = false, any = false;
        for (int i = 0; i < 3; ++i)
            t.down(i, 300 + 100 * i, 700, 10000 + i);
        for (int step = 1; step <= 4; ++step)
            for (int i = 0; i < 3; ++i) {
                auto c = t.motion(i, 300 + 100 * i, 700 + 70 * step / 4, 10100 + step * 10 + i);
                cancelled = cancelled || c.kind == D::CANCEL_APP;
                any       = any || c.fired.has_value();
            }
        OK(cancelled && !any);
        lift(t, 3, 11000);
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
        D hit;
        for (int step = 2; step <= 4; ++step)
            for (int i = 0; i < 3; ++i)
                if (auto d = t.motion(i, 300 + 100 * i, 700 + 20 * step, 1120 + step * 10 + i); d.fired)
                    hit = d;
        OK(fired(hit, eGesture::FOUR_DOWN));
        lift(t, 3);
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
        OK(!a.drop(D::PASS, 6, true, false));    // another finger the app got
        OK(a.drop(D::CANCEL_APP, 6, false, false));
        OK(!a.cancelNeeded());                   // still one cancel for the gesture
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
    std::printf("%d checks, %d failed", n, bad);
    std::puts("");
    return bad != 0;
}
