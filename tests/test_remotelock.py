"""The lock on the PC's commands (M108), executed on Windows x64: closed at
power-on and opened on the pad only, it lets nothing but PING through
(kernel/netlog.c decides, kernel/main.c obeys: checked by form)."""
import os
import unittest
from native_video import ROOT, load_renderer, load_variant

NONE, PING, TEXT, PAD, INFO, SOUND, USB = range(7)


def run_lock_rules(lib):
    """Every rule of the lock, in one go (AssertionError: the rule broken)."""
    for kind in (TEXT, PAD, INFO, SOUND, USB):
        assert lib.xo_command_allowed(kind, 0) == 0, "command %d carried out with the lock closed" % kind
    assert lib.xo_command_allowed(PING, 0) == 1, "is it alive refused"
    for kind in (PING, TEXT, PAD, INFO, SOUND, USB):
        assert lib.xo_command_allowed(kind, 1) == 1, "command %d refused with the lock open" % kind
    assert lib.xo_command_allowed(NONE, 1) == 0 and lib.xo_command_allowed(NONE, 0) == 0, "nothing understood, carried out"
    assert lib.xo_command_allowed(99, 0) == 0, "an unknown command carried out with the lock closed"


def scenario(lib):
    try:
        run_lock_rules(lib)
    except AssertionError as broken:
        return str(broken) or "a rule broken"
    return None


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class LockTests(unittest.TestCase):
    def test_every_rule_holds(self):
        self.assertIsNone(scenario(load_renderer()))


FAULTS = [
    ("everything carried out with the lock closed",
     "    return kind == XO_COMMAND_PING || open;     /* Closed: is it alive, nothing more. */", "    return 1;"),
    ("the screen read with the lock closed",
     "    return kind == XO_COMMAND_PING || open;     /* Closed: is it alive, nothing more. */",
     "    return kind == XO_COMMAND_PING || kind == XO_COMMAND_TEXT || open;"),
    ("nothing but PING with the lock open",
     "    return kind == XO_COMMAND_PING || open;     /* Closed: is it alive, nothing more. */",
     "    return kind == XO_COMMAND_PING;"),
    ("nothing understood, carried out", "    if (kind == XO_COMMAND_NONE) return 0;\n", ""),
]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class LockFaultTests(unittest.TestCase):
    def test_each_rule_taken_out_is_noticed(self):
        for name, old, new in FAULTS:
            with self.subTest(fault=name):
                self.assertIsNotNone(scenario(load_variant("kernel/netlog.c", old, new)), name)


class LockFormTests(unittest.TestCase):
    def setUp(self):
        self.main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")

    def test_the_lock_first_in_every_command(self):
        body = self.main[self.main.index("static void remote_command("):]
        body = body[:body.index("\n}\n")]
        check = body.index("    if (kind && !xo_command_allowed(kind, loop.remote_open)) {")
        self.assertLess(check, body.index("xo_netlog_listener("))         # Not even the log sent to the asker,
        self.assertLess(check, body.index("remote_seen("))                # nor its number noted,
        self.assertLess(check, body.index("    switch (kind) {"))         # before anything is carried out.
        self.assertIn("        return;\n    }\n    /* Whoever sends a valid command", body)

    def test_closed_at_power_on_and_opened_on_the_pad_only(self):
        main = self.main
        self.assertEqual(main.count("loop.remote_open = 1;"), 1)
        self.assertEqual(main.count("loop.remote_open = "), 2)               # Opened once, closed once.
        action = main[main.index("        } else if (action == XO_ACTION_NET_REMOTE) {"):]
        action = action[:action.index("        } else if (action == XO_ACTION_NET_RENEW) {")]
        self.assertLess(action.index("            } else if (loop.remote_until) {"),
                        action.index("                loop.remote_open = 1;"))
        self.assertIn("                loop.remote_until = loop.remote_buttons = 0;", action)   # Closing lets go.
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertEqual(menu.count("return XO_ACTION_NET_REMOTE;"), 1)
        netlog = (ROOT / "kernel/netlog.c").read_text(encoding="utf-8")
        self.assertIn("    return kind == XO_COMMAND_PING || open;     /* Closed: is it alive, nothing more. */", netlog)


if __name__ == "__main__":
    unittest.main()
