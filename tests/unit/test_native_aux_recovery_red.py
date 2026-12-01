"""Native startup must restore the AUX service after a worker failure."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]
ENGINE = (ROOT / "src/fcitx5/engine.cpp").read_text()
REPLY = (ROOT / "src/fcitx5/engine_reply_input.cpp").read_text()


class NativeAuxRecovery(unittest.TestCase):
    def test_create_completion_restarts_aux(self):
        # Both native and external transports complete CREATE; unlike
        # finishActivate(), that point is shared with asynchronous startup.
        create_done = REPLY.index("if (q.type==Create)")
        self.assertIn("restartAuxAfterRecovery()", REPLY[create_done:create_done + 400])
        self.assertIn("void Engine::restartAuxAfterRecovery()", ENGINE)


if __name__ == "__main__":
    unittest.main()
