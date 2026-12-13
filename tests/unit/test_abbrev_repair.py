"""Abbreviation store repair CLI: dry-run default, keep-flag replace, C oracle parity."""
import hashlib
import json
import os
import pwd
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import abbrev_repair  # noqa: E402

FULLWIDTH = {d: "０１２３４５６７８９"[d] for d in range(10)}


def key(slot):
    if slot < 10:
        return "システムデータ" + FULLWIDTH[slot]
    return "システムデータ" + FULLWIDTH[slot // 10] + FULLWIDTH[slot % 10]


FACTORY = {
    1: ("ON", "atokkh.dar", "慣用表現データ"),
    2: ("ON", "atoken.dar", "英単語・文例データ"),
    3: ("OFF", "atokeb.dar", "経済・ビジネス用語データ"),
    4: ("OFF", "atokci.dar", "コンピュータ・インターネット用語データ"),
    5: ("OFF", "j_ekimei.dar", "乗換案内 駅名省入力データ"),
}

DANGER = "a" * 232
SAFE231 = "b" * 231
OTHER_DANGER = "c" * 232


def abbrev_lines(values):
    lines = ["[省入力データ]"]
    for slot in range(1, 31):
        if slot in values:
            lines.append("%s=%s" % (key(slot), values[slot]))
    return lines


def store_text(overrides=None, omit=(), eol="\r\n"):
    values = {
        1: "ON,1," + DANGER + ",危険１",
        2: "OFF,1," + DANGER + ",危険２",
        3: "ON,1," + DANGER + ",危険３",
        4: "ON,1," + SAFE231 + ",対照",
        5: "OFF,1,j_ekimei.dar,乗換案内 駅名省入力データ",
    }
    if overrides:
        values.update(overrides)
    for slot in omit:
        values.pop(slot, None)
    body = ["[辞書セット]", "第一辞書セット=ATOK", ""]
    body += abbrev_lines(values)
    body += ["", "[Other]", key(1) + "=ON,1," + OTHER_DANGER + ",x"]
    return eol.join(body) + eol


def danger_store(overrides=None, omit=(), eol="\r\n"):
    return store_text(overrides, omit, eol).encode("utf-8")


def factory_store():
    values = {slot: "%s,1,%s,%s" % FACTORY[slot] for slot in FACTORY}
    return danger_store(overrides=values)


class OracleMixin:
    @classmethod
    def build_oracle(cls):
        cls.scratch = tempfile.TemporaryDirectory(prefix="abbrev-repair-")
        cls.oracle = Path(cls.scratch.name) / "abbrev_oracle"
        subprocess.run(
            ["gcc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(ROOT / "src/ipc"),
             str(ROOT / "tools/abbrev_oracle.c"), "-o", str(cls.oracle)],
            check=True)

    @classmethod
    def destroy_oracle(cls):
        cls.scratch.cleanup()

    def oracle_json(self, data, limit=231):
        cp = subprocess.run([str(self.oracle), "--limit", str(limit)],
                            input=data, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, check=False)
        self.assertIn(cp.returncode, (0, 1), cp.stderr)
        obj = json.loads(cp.stdout.decode("utf-8"))
        self.assertEqual(1, obj["schema"])
        self.assertEqual(len(data), obj["input_bytes"])
        return obj


class StoreFixture:
    def __del__(self):
        if hasattr(self, "prefix_temp"):
            self.prefix_temp.cleanup()

    def __init__(self, parent, data):
        self.account = pwd.getpwuid(os.geteuid()).pw_name
        self.root = Path(parent) / "store"
        users = self.root / "users"
        account = users / self.account
        for directory in (self.root, users, account):
            directory.mkdir()
            os.chmod(directory, 0o700)
        self.file = account / "atokx3.aen"
        self.file.write_bytes(data)
        os.chmod(self.file, 0o600)
        self.prefix_temp = tempfile.TemporaryDirectory(prefix="ar-", dir="/tmp")
        self.prefix = Path(self.prefix_temp.name)
        for _, basename, _ in FACTORY.values():
            (self.prefix / basename).write_bytes(b"dar")
        self.sha = hashlib.sha256(data).hexdigest()

    def run(self, *args, env=None):
        argv = [sys.executable, str(ROOT / "tools/abbrev_repair.py"),
                "--store", str(self.root),
                "--systemdic-prefix", str(self.prefix)] + list(args)
        return subprocess.run(argv, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, env=env, check=False)

    def backups(self):
        return sorted(p.name for p in self.file.parent.glob(
            self.file.name + ".bak.*"))


@unittest.skipIf(os.geteuid() == 0, "repair refuses root")
class AbbrevRepairCliTest(unittest.TestCase, OracleMixin):
    @classmethod
    def setUpClass(cls):
        cls.build_oracle()

    @classmethod
    def tearDownClass(cls):
        cls.destroy_oracle()

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="abbrev-store-")
        self.addCleanup(self.tmp.cleanup)

    def test_dry_run_default_does_not_write(self):
        store = StoreFixture(self.tmp.name, danger_store())
        cp = store.run()
        self.assertEqual(0, cp.returncode, cp.stderr)
        self.assertEqual(store.sha, hashlib.sha256(store.file.read_bytes()).hexdigest())
        self.assertEqual([], store.backups())
        self.assertEqual(
            ["users"],
            sorted(p.name for p in store.root.iterdir()))

    def test_repair_keep_flag_default(self):
        store = StoreFixture(self.tmp.name, danger_store())
        original = store.file.read_bytes()
        cp = store.run("--repair", "--yes")
        self.assertEqual(0, cp.returncode, cp.stderr)
        after = store.file.read_bytes()
        text = after.decode("utf-8")
        self.assertIn("%s=ON,1,atokkh.dar,慣用表現データ" % key(1), text)
        self.assertIn("%s=OFF,1,atoken.dar,英単語・文例データ" % key(2), text)
        self.assertIn("%s=ON,1,atokeb.dar,経済・ビジネス用語データ" % key(3), text)
        self.assertIn("%s=ON,1,%s,対照" % (key(4), SAFE231), text)
        self.assertIn("%s=OFF,1,j_ekimei.dar,乗換案内 駅名省入力データ" % key(5), text)
        self.assertIn("%s=ON,1,%s,x" % (key(1), OTHER_DANGER), text)
        self.assertEqual(original.count(b"\r\n"), after.count(b"\r\n"))
        self.assertEqual(original.count(b"\n"), after.count(b"\n"))
        # [Other] section bytes untouched.
        self.assertEqual(original[original.index(b"[Other]"):],
                         after[after.index(b"[Other]"):])
        self.assertNotIn(DANGER, text)
        # backup keeps original bytes, and oracle now reports clean.
        backups = store.backups()
        self.assertEqual(1, len(backups))
        self.assertEqual(store.sha,
                         hashlib.sha256((store.file.parent / backups[0]).read_bytes()).hexdigest())
        obj = self.oracle_json(after)
        self.assertTrue(obj["parse_ok"])
        self.assertEqual(0, obj["scans"][0]["unsafe"])
        self.assertEqual([], [s for s in obj["slots"] if s["found"] != 0
                              or s["basename_len"] > 231])

    def test_repair_preserves_noncanonical_key(self):
        unrelated = (" " + key(1) + "=unrelated\r\n").encode()
        data = danger_store().replace(b"[Other]", unrelated + b"[Other]")
        store = StoreFixture(self.tmp.name, data)
        cp = store.run("--repair", "--yes")
        self.assertEqual(0, cp.returncode, cp.stderr)
        self.assertIn(unrelated, store.file.read_bytes())

    def test_already_clean_no_write(self):
        store = StoreFixture(self.tmp.name, factory_store())
        cp = store.run("--repair", "--yes")
        self.assertEqual(0, cp.returncode, cp.stderr)
        self.assertEqual(store.sha, hashlib.sha256(store.file.read_bytes()).hexdigest())
        self.assertEqual([], store.backups())

    def test_long_prefix_rejects_unsafe_unrepaired_slot(self):
        store = StoreFixture(self.tmp.name, danger_store())
        long_prefix = Path(self.tmp.name) / "long-systemdic-prefix"
        long_prefix.mkdir()
        for _, basename, _ in FACTORY.values():
            (long_prefix / basename).write_bytes(b"dar")
        self.assertGreater(len(os.fsencode(str(long_prefix) + "/")), 28)
        cp = store.run("--systemdic-prefix", str(long_prefix), "--repair", "--yes")
        self.assertNotEqual(0, cp.returncode)
        self.assertEqual(store.sha, hashlib.sha256(store.file.read_bytes()).hexdigest())
        self.assertEqual([], store.backups())

    def test_selected_slot_does_not_repair_other_slots(self):
        store = StoreFixture(self.tmp.name, danger_store())
        cp = store.run("--repair", "--yes", "--slot", "1")
        self.assertNotEqual(0, cp.returncode)
        self.assertEqual(store.sha, hashlib.sha256(store.file.read_bytes()).hexdigest())
        self.assertEqual([], store.backups())

    def test_long_prefix_without_232_byte_names_is_not_safe(self):
        values = {slot: "%s,1,%s,%s" % FACTORY[slot] for slot in (1, 2, 3)}
        store = StoreFixture(self.tmp.name, danger_store(overrides=values))
        long_prefix = Path(self.tmp.name) / "long-systemdic-prefix"
        long_prefix.mkdir()
        for _, basename, _ in FACTORY.values():
            (long_prefix / basename).write_bytes(b"dar")
        for args in ((), ("--repair", "--yes")):
            with self.subTest(args=args):
                cp = store.run("--systemdic-prefix", str(long_prefix), *args)
                self.assertNotEqual(0, cp.returncode)
                self.assertEqual(store.sha, hashlib.sha256(store.file.read_bytes()).hexdigest())
                self.assertEqual([], store.backups())

    def test_slot6_danger_refused(self):
        data = danger_store(overrides={6: "ON,1," + DANGER + ",危険６"})
        store = StoreFixture(self.tmp.name, data)
        cp = store.run("--repair", "--yes")
        self.assertEqual(4, cp.returncode)
        self.assertEqual(store.sha, hashlib.sha256(store.file.read_bytes()).hexdigest())
        self.assertEqual([], store.backups())

    def test_missing_rows_refused(self):
        store = StoreFixture(self.tmp.name, danger_store(omit=(2,)))
        cp = store.run("--repair", "--yes")
        self.assertEqual(4, cp.returncode)
        self.assertEqual(store.sha, hashlib.sha256(store.file.read_bytes()).hexdigest())
        self.assertEqual([], store.backups())

    def test_lock_busy(self):
        store = StoreFixture(self.tmp.name, danger_store())
        lock = store.root / ".connector-lock"
        holder = subprocess.Popen(
            [sys.executable, "-c",
             "import fcntl,sys,time;"
             "fd=open(sys.argv[1],'a+');"
             "fcntl.flock(fd,fcntl.LOCK_EX);time.sleep(30)", str(lock)])
        try:
            time.sleep(0.5)
            cp = store.run("--repair", "--yes")
            self.assertEqual(3, cp.returncode)
            self.assertEqual(store.sha,
                             hashlib.sha256(store.file.read_bytes()).hexdigest())
            self.assertEqual([], store.backups())
            cp = store.run()
            self.assertEqual(0, cp.returncode, cp.stderr)
        finally:
            holder.terminate()
            holder.wait()

    def test_restore(self):
        store = StoreFixture(self.tmp.name, danger_store())
        cp = store.run("--repair", "--yes")
        self.assertEqual(0, cp.returncode, cp.stderr)
        backup = store.file.parent / store.backups()[0]
        cp = store.run("--restore", str(backup), "--yes")
        self.assertEqual(0, cp.returncode, cp.stderr)
        self.assertEqual(store.sha, hashlib.sha256(store.file.read_bytes()).hexdigest())
        self.assertEqual(2, len(store.backups()))

    def test_dry_run_restore_does_not_write(self):
        store = StoreFixture(self.tmp.name, danger_store())
        cp = store.run("--repair", "--yes")
        self.assertEqual(0, cp.returncode, cp.stderr)
        backup = store.file.parent / store.backups()[0]
        before = store.file.read_bytes()
        backups = store.backups()
        cp = store.run("--dry-run", "--restore", str(backup), "--yes")
        self.assertNotEqual(0, cp.returncode)
        self.assertEqual(before, store.file.read_bytes())
        self.assertEqual(backups, store.backups())

    def test_restore_busy(self):
        store = StoreFixture(self.tmp.name, danger_store())
        cp = store.run("--repair", "--yes")
        self.assertEqual(0, cp.returncode, cp.stderr)
        backup = store.file.parent / store.backups()[0]
        repaired = store.file.read_bytes()
        lock = store.root / ".connector-lock"
        holder = subprocess.Popen(
            [sys.executable, "-c",
             "import fcntl,sys,time;"
             "fd=open(sys.argv[1],'a+');"
             "fcntl.flock(fd,fcntl.LOCK_EX);time.sleep(30)", str(lock)])
        try:
            time.sleep(0.5)
            cp = store.run("--restore", str(backup), "--yes")
            self.assertEqual(3, cp.returncode)
            self.assertEqual(repaired, store.file.read_bytes())
            self.assertEqual(1, len(store.backups()))
        finally:
            holder.terminate()
            holder.wait()

    def test_bad_file_mode_refused(self):
        store = StoreFixture(self.tmp.name, danger_store())
        os.chmod(store.file, 0o644)
        cp = store.run("--repair", "--yes")
        self.assertNotEqual(0, cp.returncode)
        self.assertEqual(store.sha, hashlib.sha256(store.file.read_bytes()).hexdigest())
        self.assertEqual([], store.backups())

    def test_diagnostic_hides_danger_value(self):
        store = StoreFixture(self.tmp.name, danger_store())
        cp = store.run()
        self.assertEqual(0, cp.returncode, cp.stderr)
        output = cp.stdout.decode("utf-8") + cp.stderr.decode("utf-8")
        self.assertNotIn(DANGER, output)
        self.assertNotIn(OTHER_DANGER, output)

    def test_oracle_required_for_repair(self):
        store = StoreFixture(self.tmp.name, danger_store())
        env = dict(os.environ, ATOK_ABBREV_ORACLE="/nonexistent/abbrev_oracle")
        cp = store.run("--repair", "--yes", env=env)
        self.assertEqual(2, cp.returncode)
        self.assertEqual(store.sha, hashlib.sha256(store.file.read_bytes()).hexdigest())
        self.assertEqual([], store.backups())


class AbbrevParserParityTest(unittest.TestCase, OracleMixin):
    @classmethod
    def setUpClass(cls):
        cls.build_oracle()

    @classmethod
    def tearDownClass(cls):
        cls.destroy_oracle()

    def fixtures(self):
        one = store_text()
        return {
            "danger": one.encode(),
            "factory": factory_store(),
            "quoted": store_text(
                overrides={1: '"ON,1,%s,x"' % DANGER}).encode(),
            "lf_only": store_text(eol="\n").encode(),
            "no_final_newline": one.rstrip("\r\n").encode(),
            "other_only": ("\r\n".join(
                ["[Other]", key(1) + "=ON,1," + OTHER_DANGER + ",x"])
                + "\r\n").encode(),
            "section_space": one.replace("省入力データ]", "省入力データ ]",
                                         1).encode(),
            "fieldcount": one.replace(
                key(1) + "=ON,1," + DANGER,
                key(1) + "=ON,1," + DANGER + ",a,b").encode(),
            "bad_flag": one.replace("ON,1," + DANGER,
                                    "on,1," + DANGER, 1).encode(),
            "bad_type": one.replace(key(1) + "=ON,1",
                                    key(1) + "=ON,2", 1).encode(),
            "empty_basename": one.replace(DANGER + ",危険１",
                                          ",危険１", 1).encode(),
            "nonkey": one.replace(key(30), "システムデータ０", 1).encode(),
            "slot31": one.replace("[Other]", "[Other]\n"
                                  "システムデータ３１=ON,1,q", 1).encode(),
            "empty": b"",
            "comment": b"#x\r\n;\r\n",
            "bom": b"\xef\xbb\xbf" + ("[省入力データ]\r\n"
                                      + key(1) + "=ON,1,ok").encode(),
            "bad_utf8": "[省入力データ]\r\n".encode()
                        + (key(1) + "=ON,1,").encode() + b"\xff\xfe\r\n",
            "nul": "[省入力データ]\x00\r\n".encode()
                   + (key(1) + "=ON,1,ok").encode(),
        }

    def compare(self, py, c):
        self.assertEqual(py["schema"], c["schema"])
        self.assertEqual(py["input_bytes"], c["input_bytes"])
        self.assertEqual(py["parse_ok"], c["parse_ok"])
        self.assertEqual({s["limit"]: s["unsafe"] for s in py["scans"]},
                         {s["limit"]: s["unsafe"] for s in c["scans"]})
        def norm(slots):
            return {s["slot"]: (s["found"], s["failure"], s["failure_code"],
                                s["field_count"], s.get("flag", ""),
                                s.get("flag_len", 0), s.get("basename_len", 0),
                                s.get("label_len", 0)) for s in slots}
        self.assertEqual(norm(py["slots"]), norm(c["slots"]))

    def test_parity(self):
        for name, data in self.fixtures().items():
            for limit in (0, 1, 230, 231, 232):
                with self.subTest(name=name, limit=limit):
                    py = abbrev_repair.audit_bytes(data, limits=(limit,))
                    c = self.oracle_json(data, limit=limit)
                    self.compare(py, c)

    def test_danger_detected(self):
        py = abbrev_repair.audit_bytes(danger_store(), limits=(231,))
        self.assertTrue(py["parse_ok"])
        self.assertEqual(1, py["scans"][0]["unsafe"])
        dangerous = [s for s in py["slots"]
                     if s["found"] == -1 and s["failure"] == "BASENAME_LENGTH"]
        self.assertEqual([1, 2, 3], [s["slot"] for s in dangerous])
        self.assertEqual(0, [s for s in py["slots"] if s["slot"] == 4][0]["found"])

    def test_agreement_helper_rejects_mismatch(self):
        py = abbrev_repair.audit_bytes(factory_store(), limits=(231,))
        bad = json.loads(json.dumps(py))
        bad["parse_ok"] = not bad["parse_ok"]
        with self.assertRaises(abbrev_repair.ParserMismatch):
            abbrev_repair.require_agreement(py, bad, (231,))
        bad = json.loads(json.dumps(py))
        bad["scans"][0]["unsafe"] = 1
        with self.assertRaises(abbrev_repair.ParserMismatch):
            abbrev_repair.require_agreement(py, bad, (231,))


if __name__ == "__main__":
    unittest.main()
