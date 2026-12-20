from pathlib import Path
import unittest

log = Path("build/uart.log").read_text()
lines = log.splitlines()


class TestSortLine(unittest.TestCase):

    def test_classification(self):
        expected = [
            (1, 250, "LIGHT", "A"),
            (2, 800, "MEDIUM", "B"),
            (3, 2000, "HEAVY", "C"),
            (4, 1700, "HEAVY", "C"),
            (5, 300, "LIGHT", "A"),
            (6, 450, "LIGHT", "A"),
            (7, 1200, "MEDIUM", "B"),
            (8, 3000, "HEAVY", "C")
        ]

        actual = [line for line in lines
                  if line.startswith("[SORT]")]

        wanted = [
            f"[SORT] #{i} {w} g {t} -> Lane {lane}"
            for i, w, t, lane in expected
        ]

        self.assertEqual(actual, wanted)

    def test_delivery(self):
        for i in [1, 2, 3, 6, 7, 8]:
            self.assertIn(
                f"[WATCHDOG] Delivered safely #{i}",
                lines
            )

        self.assertEqual(
            log.count("Delivered safely"), 6
        )

    def test_jam_detection(self):
        self.assertIn("[WATCHDOG] Timeout #4", lines)
        self.assertEqual(log.count("[STATE] JAM"), 1)
        self.assertEqual(log.count("Timeout #"), 1)

    def test_emergency_stop(self):
        self.assertIn("[STATE] ESTOPPED", lines)
        self.assertIn("[WATCHDOG] Cancelled #5", lines)
        self.assertNotIn("[WATCHDOG] Timeout #5", lines)

    def test_reset_protection(self):
        self.assertEqual(
            log.count("[WARNING] Reset rejected"), 2
        )

    def test_recovery(self):
        self.assertEqual(
            log.count("[RECOVERY] Reset successful"), 2
        )

        self.assertEqual(
            log.count("[STATE] RECOVERING"), 2
        )

    def test_gpio_outputs(self):
        outputs = [
            line for line in lines
            if line.startswith("[GPIO]")
        ]

        modes = {
            "A": "motor=1 B=0 C=0 fault=0",
            "B": "motor=1 B=1 C=0 fault=0",
            "C": "motor=1 B=0 C=1 fault=0",
            "F": "motor=0 B=0 C=0 fault=1",
            "-": "motor=0 B=0 C=0 fault=0"
        }

        sequence = "A-B-C-CFF-AFF-A-B-C-"

        expected = [
            "[GPIO] " + modes[m]
            for m in sequence
        ]

        self.assertEqual(outputs, expected)

    def test_statistics(self):
        self.assertIn(
            "[STATS] A=2 B=2 C=2 jams=1 stops=1",
            lines
        )

    def test_final_state(self):
        states = [
            line for line in lines
            if line.startswith("[STATE]")
        ]

        self.assertEqual(states[-1], "[STATE] IDLE")
        self.assertIn("[TEST] PASS", lines)
        self.assertNotIn("[ERROR]", log)


if __name__ == "__main__":
    unittest.main(verbosity=2)
