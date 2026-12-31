import hashlib
import unittest
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from audit_gta2_macos import observations, window_observations


def state(t, mode=1, **values):
    return dict(time_ms=t, frontend=0, game_state=mode,
                ped_position_q14=[1, 2, 3], world_tick_u16=10, **values)


def wline(why, mode, w, h, present="direct", dw=1512, dh=982):
    return (f"[window] {why}: {mode}, {w}x{h} points, {w*2}x{h*2} pixels, "
            f"display 0 {dw}x{dh} at 120 Hz, {present} presentation; usable {dw}x{dh - 70}, top inset 33\n")


class WindowObservations(unittest.TestCase):
    keys = "1:host-fullscreen,2:host-windowed,3:host-size=800x600"
    shown = [dict(shown_per_s=30.0), dict(shown_per_s=30.3)]

    def good(self):
        return (wline("start", "windowed", 1280, 960) + wline("host-fullscreen", "fullscreen", 1512, 949)
                + wline("host-windowed", "windowed", 1280, 960) + wline("host-size", "windowed", 800, 600))

    def test_all_states_confirmed(self):
        c = window_observations(self.good(), self.keys, self.shown)
        for k in ("window_fullscreen", "window_restored", "window_resized", "window_direct_throughout",
                  "window_frames_after"):
            self.assertTrue(c[k], k)
        self.assertEqual(len(c["window_states"]), 4)

    def test_fullscreen_must_cover_the_display(self):
        for wrong in ("1512x982", "1512x900", "1280x949"):
            log = self.good().replace("host-fullscreen: fullscreen, 1512x949", "host-fullscreen: fullscreen, " + wrong)
            self.assertFalse(window_observations(log, self.keys, self.shown)["window_fullscreen"], wrong)

    def test_still_fullscreen_after_windowed_fails(self):
        log = self.good().replace("host-windowed: windowed", "host-windowed: fullscreen")
        self.assertFalse(window_observations(log, self.keys, self.shown)["window_restored"])

    def test_wrong_size_and_missing_report_fail(self):
        log = self.good().replace("host-size: windowed, 800x600", "host-size: windowed, 1280x960")
        self.assertFalse(window_observations(log, self.keys, self.shown)["window_resized"])
        self.assertFalse(window_observations(wline("start", "windowed", 1, 1), self.keys, self.shown)["window_resized"])

    def test_memory_presentation_or_stalled_frames_fail(self):
        log = self.good().replace("host-size: windowed, 800x600 points, 1600x1200 pixels, display 0 1512x982 at 120 Hz, direct presentation",
                                  "host-size: windowed, 800x600 points, 1600x1200 pixels, display 0 1512x982 at 120 Hz, memory presentation")
        self.assertFalse(window_observations(log, self.keys, self.shown)["window_direct_throughout"])
        self.assertFalse(window_observations(self.good(), self.keys, [dict(shown_per_s=30.0), dict(shown_per_s=3.0)])["window_frames_after"])
        self.assertFalse(window_observations("", self.keys, self.shown)["window_direct_throughout"])


class AuditObservations(unittest.TestCase):
    def test_menu_does_not_count_as_gameplay(self):
        playing, episodes, checks = observations([dict(time_ms=0, frontend=1)], {}, {})
        self.assertEqual(playing, [])
        self.assertEqual(episodes, 0)
        self.assertFalse(checks["two_gameplay_episodes"])

    def test_pause_and_missing_read_are_not_new_episodes(self):
        states = [state(0), state(1000, 2), state(2000, 2),
                  dict(time_ms=3000, frontend=0, game_state=None), state(4000)]
        _, episodes, checks = observations(states, {}, {})
        self.assertEqual(episodes, 1)
        self.assertTrue(checks["pause_resume"])

    def test_pause_must_freeze_world_tick(self):
        states = [state(0, 2), state(1000, 2), state(2000)]
        states[1]["world_tick_u16"] = 11
        self.assertFalse(observations(states, {}, {})[2]["pause_resume"])

    def test_save_sequence_requires_loading_after_payment(self):
        states = [state(0, cash=500000), state(1000, cash=450000),
                  dict(time_ms=2000, frontend=1), state(3000, cash=950000)]
        _, episodes, checks = observations(states, {}, {"player/plyslot0.svg": "nonempty"})
        self.assertEqual(episodes, 2)
        self.assertTrue(checks["new_status_save"])
        self.assertTrue(checks["cash_save_load_sequence"])
        states[-1]["cash"] = 500000  # starting a new area instead of loading
        self.assertFalse(observations(states, {}, {})[2]["cash_save_load_sequence"])
        self.assertFalse(observations(states, {}, {"empty.svg": hashlib.sha256(b"").hexdigest()})[2]["new_status_save"])

    def test_driving_requires_same_car_motion_under_forward_input(self):
        states = [state(0, vehicle=100, vehicle_position_q14=[1, 2, 3], held_actions=1),
                  state(1000, vehicle=100, vehicle_position_q14=[8193, 2, 3]),
                  state(2000, vehicle=0)]
        checks = observations(states, {}, {})[2]
        self.assertTrue(checks["vehicle_motion"])
        self.assertTrue(checks["vehicle_exit_after_driving"])
        self.assertFalse(observations(states[:2], {}, {})[2]["vehicle_exit_after_driving"])
        states[1]["time_ms"] = 5000
        self.assertFalse(observations(states, {}, {})[2]["vehicle_motion"])
        states[1]["time_ms"] = 1000
        states[1]["vehicle"] = 101
        self.assertFalse(observations(states, {}, {})[2]["vehicle_motion"])
        states[1]["vehicle"] = 100
        states[1]["vehicle_position_q14"] = [1, 2, 3]
        self.assertFalse(observations(states, {}, {})[2]["vehicle_motion"])
        states[1]["vehicle_position_q14"] = [2, 2, 3]
        self.assertFalse(observations(states, {}, {})[2]["vehicle_motion"])
        states[1]["vehicle_position_q14"] = [1, 2, 8195]
        self.assertFalse(observations(states, {}, {})[2]["vehicle_motion"])
        states[1]["vehicle_position_q14"] = [8193, 2, 3]
        states[0]["held_actions"] = 0
        self.assertFalse(observations(states, {}, {})[2]["vehicle_motion"])

    def test_reload_needs_existing_unchanged_save_and_loaded_cash(self):
        saves = {"player/plyslot0.svg": "saved-status"}
        states = [state(0, cash=950000)]
        self.assertTrue(observations(states, saves, saves)[2]["loaded_status_fixture"])
        self.assertFalse(observations(states, {}, saves)[2]["loaded_status_fixture"])
        self.assertFalse(observations(states, saves, {"player/plyslot0.svg": "changed"})[2]["loaded_status_fixture"])
        states[0]["cash"] = 500000
        self.assertFalse(observations(states, saves, saves)[2]["loaded_status_fixture"])


if __name__ == "__main__":
    unittest.main()
