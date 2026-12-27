#include "../Touch.hpp"
#include <cstdio>

static int bad = 0, n = 0;
#define OK(x) do { ++n; if (!(x)) { ++bad; std::printf("FAIL %s:%d %s", __FILE__, __LINE__, #x); std::puts(""); } } while (0)

using D = STouchDecision;

static CTouch make(bool replay = true) {
    CTouch t;
    t.setScreen(952, 1520);
    t.setReplay(replay);
    return t;
}

static bool fired(const D& d, eGesture g) {
    return d.fired && *d.fired == g;
}

// Fingers land 10 ms apart around the middle, then all move by (dx, dy) in four steps.
// Returns the decision that fired, or the last one.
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
    for (int i = 0; i < fingers; ++i)
        t.up(i, start + 400 + i);
    return hit.fired ? hit : last;
}

int main() {
    { // bottom_up_streams_overview (fallback mode, as shipped: claimed from the first touch)
        auto t = make(false);
        auto a = t.down(0, 476, 1515, 1);
        auto b = t.motion(0, 476, 1470, 2);
        auto c = t.motion(0, 476, 1400, 3);
        auto e = t.up(0, 4);
        OK(a.kind == D::CLAIM && b.kind == D::CLAIM && c.kind == D::CLAIM && e.kind == D::CLAIM);
        OK(b.overviewMessage == "begin");
        OK(c.overviewMessage == "update,70.000,3");
        OK(e.overviewMessage == "end,0,4");
        OK(!a.fired && !b.fired && !c.fired && !e.fired);
    }
    { // left_in_fires_previous
        auto t = make();
        t.down(0, 5, 700, 1);
        auto d = t.motion(0, 50, 700, 2);
        OK(d.kind == D::CLAIM && fired(d, eGesture::EDGE_LEFT_IN));
        OK(!t.motion(0, 120, 700, 3).fired); // once per swipe
        OK(t.up(0, 4).kind == D::CLAIM);
    }
    { // right_in_fires_next
        auto t = make();
        t.down(0, 948, 700, 1);
        OK(fired(t.motion(0, 900, 700, 2), eGesture::EDGE_RIGHT_IN));
        t.up(0, 3);
    }
    { // edge_along_edge_is_released
        auto t = make();
        OK(t.down(0, 5, 700, 1).kind == D::HOLD);
        auto d = t.motion(0, 8, 760, 2);
        OK(d.kind == D::RELEASE && !d.fired);
        OK(t.motion(0, 9, 800, 3).kind == D::PASS); // the rest goes to the app
        OK(t.up(0, 4).kind == D::PASS);
    }
    { // tap_in_edge_zone_is_released
        auto t = make();
        OK(t.down(0, 5, 700, 1).kind == D::HOLD);
        OK(t.up(0, 2).kind == D::RELEASE);
    }
    { // fallback_edge_touch_is_claimed
        auto t = make(false);
        OK(t.down(0, 5, 700, 1).kind == D::CLAIM);
        OK(t.up(0, 2).kind == D::CLAIM);
        OK(t.down(0, 5, 700, 3).kind == D::CLAIM);
        OK(t.motion(0, 8, 760, 4).kind == D::CLAIM); // along the edge: still ours, never released
        OK(t.up(0, 5).kind == D::CLAIM);
    }
    { // away_from_edge_passes
        auto t = make(false);
        OK(t.down(0, 476, 700, 1).kind == D::PASS);
        OK(t.motion(0, 476, 600, 2).kind == D::PASS);
        OK(t.up(0, 3).kind == D::PASS);
    }
    { // two_fingers_never_held
        auto t = make(false);
        OK(t.down(0, 400, 700, 1).kind == D::PASS);
        OK(t.down(1, 500, 700, 11).kind == D::PASS);
        OK(t.motion(0, 400, 600, 20).kind == D::PASS);
        OK(t.motion(1, 500, 600, 21).kind == D::PASS);
        OK(t.up(0, 30).kind == D::PASS && t.up(1, 31).kind == D::PASS);
    }
    { // three_down_fires_close
        auto t = make();
        OK(fired(swipe(t, 3, 0, 70), eGesture::THREE_DOWN));
    }
    { // three_sideways_fires_cycle
        auto t = make();
        OK(fired(swipe(t, 3, -70, 0), eGesture::THREE_LEFT));
        OK(fired(swipe(t, 3, 70, 0, 5000), eGesture::THREE_RIGHT));
    }
    { // four_down_fires_menu
        auto t = make();
        auto d = swipe(t, 4, 0, 70);
        OK(fired(d, eGesture::FOUR_DOWN));
    }
    { // late_third_finger_is_not_a_gesture
        auto t = make(false);
        OK(t.down(0, 400, 700, 1).kind == D::PASS);
        OK(t.down(1, 500, 700, 11).kind == D::PASS);
        OK(t.motion(0, 400, 670, 50).kind == D::PASS);
        OK(t.motion(1, 500, 670, 51).kind == D::PASS);
        OK(t.down(2, 600, 700, 300).kind == D::PASS);
        bool any = false;
        for (int s = 1; s <= 4; ++s)
            for (int i = 0; i < 3; ++i) {
                auto d = t.motion(i, 400 + 100 * i, 700 + 25 * s, 300 + s * 10 + i);
                any |= d.fired.has_value() || d.kind != D::PASS;
            }
        OK(!any);
    }
    { // fallback_multi_finger_cancels_app
        auto t = make(false);
        auto d = swipe(t, 3, 0, 70);
        OK(d.kind == D::CANCEL_APP && fired(d, eGesture::THREE_DOWN));
    }
    { // overview_open_only_close
        auto t = make();
        t.setOverviewOpen(true);
        OK(t.down(0, 5, 700, 1).kind == D::PASS); // the side edges are left to the overview
        OK(!t.motion(0, 50, 700, 2).fired);
        t.up(0, 3);
        OK(!swipe(t, 3, -70, 0).fired);
        OK(fired(swipe(t, 3, 0, 70, 3000), eGesture::THREE_DOWN));
        t.down(0, 476, 1515, 6000);
        auto d = t.motion(0, 476, 1460, 6001);
        OK(fired(d, eGesture::EDGE_BOTTOM_UP) && !d.overviewMessage);
        t.up(0, 6002);
    }
    { // overview_mode_follows_lease
        auto t = make();
        t.setOverviewOpen(true);
        t.setOverviewOpen(false);
        t.down(0, 5, 700, 1);
        OK(fired(t.motion(0, 50, 700, 2), eGesture::EDGE_LEFT_IN));
        t.up(0, 3);
    }
    { // device_cancel_resets
        auto t = make();
        t.down(0, 476, 1515, 1);
        t.motion(0, 476, 1470, 2);
        auto c = t.cancel();
        OK(c.kind == D::PASS && c.overviewMessage == "end,1,0");
        OK(t.down(0, 476, 700, 3).kind == D::PASS);
        OK(t.up(0, 4).kind == D::PASS);
    }
    { // gesture_names_parse
        OK(gestureFromName("edge:bottom:up") == eGesture::EDGE_BOTTOM_UP);
        OK(gestureFromName("edge:left:in") == eGesture::EDGE_LEFT_IN);
        OK(gestureFromName("edge:right:in") == eGesture::EDGE_RIGHT_IN);
        OK(gestureFromName("3:left") == eGesture::THREE_LEFT);
        OK(gestureFromName("3:right") == eGesture::THREE_RIGHT);
        OK(gestureFromName("3:down") == eGesture::THREE_DOWN);
        OK(gestureFromName("4:down") == eGesture::FOUR_DOWN);
        OK(!gestureFromName("edge:top:down") && !gestureFromName(""));
    }
    { // nothing unexpected throws or sticks: up and motion for unknown ids, a huge id
        auto t = make(false);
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
