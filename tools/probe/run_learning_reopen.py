#!/usr/bin/env python3
"""Check real-LE candidate learning across CloseIF and a process reopen.

Both invocations share one disposable container and its single fresh tmpfs
store. Product assets are mounted read-only; only the requested output
directory is writable from the container.
"""
import argparse
import json
import pathlib
import re
import subprocess
import sys

from external_paths import assets, runtime, test_image, test_library_mounts


def first_candidate(log, label):
    match = re.search(rf"^{re.escape(label)} encoding=\d+ length=\d+ text=(.*)$", log, re.M)
    if not match:
        raise RuntimeError(f"could not observe {label} in probe output")
    return match.group(1)


def candidates(log):
    return re.findall(r"^aux_candidate encoding=\d+ length=\d+ text=(.*)$", log, re.M)


def committed_text(log):
    return first_candidate(log, "commit")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output-dir", required=True, type=pathlib.Path)
    args = parser.parse_args()
    workspace = pathlib.Path(__file__).resolve().parents[2]
    output = args.output_dir.expanduser().resolve()
    if output.exists():
        if not output.is_dir() or any(output.iterdir()):
            raise SystemExit(f"refusing to overwrite non-empty output directory: {output}")
    else:
        output.mkdir(parents=True)

    external = assets()
    runtime_dir = runtime()
    image = test_image()
    command = [
        "docker", "run", "--rm", "--init", "--pull=never", "--network=none", "--read-only",
        "--cap-drop=ALL", "--security-opt=no-new-privileges", "--pids-limit=32",
        "--memory=256m", "--user=1000:1000", "--ulimit=core=0", "--ulimit=cpu=30",
        "--tmpfs=/tmp:rw,nosuid,nodev,size=16m", "--env=HOME=/tmp",
        "--mount", f"type=bind,source={workspace},target=/work,readonly",
        "--mount", f"type=bind,source={external / 'root'},target=/product,readonly",
        "--mount", f"type=bind,source={external / 'root/opt/atokx3'},target=/opt/atokx3,readonly",
        "--mount", f"type=bind,source={runtime_dir},target=/opt/atokx3/lib/server,readonly",
        "--mount", f"type=bind,source={external / 'root/etc/opt/atokx3'},target=/etc/opt/atokx3,readonly",
        "--mount", f"type=bind,source={workspace / 'tools/probe/passwd'},target=/etc/passwd,readonly",
        "--mount", f"type=bind,source={output},target=/out",
        "--tmpfs=/var/lib/iiim/le/atokx3:rw,nosuid,nodev,size=32m,uid=1000,gid=1000",
    ]
    command += test_library_mounts()
    command += ["--entrypoint=/bin/sh", image, "-c", r'''
set +e
PROBE_WORD=kanji PROBE_KEYS=SPACE,SPACE,AUXCOMMIT3,TYPE:kanji,SPACE,SPACE,ESC \
PROBE_AUX_IDENTITY=1 PROBE_AUX_VISIBLE_ONLY=1 PROBE_EXIT_STYLE=quick \
  /lib32/ld-linux.so.2 \
  --library-path /lib32:/usr/lib32:/opt/atokx3/lib/server \
  /work/build/probe/le_probe /product/usr/lib/iiim/le/atokx3/atokx3.so lazy convert \
  > /out/learn.log 2>&1
learn_status=$?
if [ "$learn_status" -eq 0 ]; then
  PROBE_WORD=kanji PROBE_KEYS=SPACE,SPACE,ESC PROBE_AUX_IDENTITY=1 \
    PROBE_AUX_VISIBLE_ONLY=1 PROBE_EXIT_STYLE=quick /lib32/ld-linux.so.2 \
    --library-path /lib32:/usr/lib32:/opt/atokx3/lib/server \
    /work/build/probe/le_probe /product/usr/lib/iiim/le/atokx3/atokx3.so lazy convert \
    > /out/reopen.log 2>&1
  reopen_status=$?
else
  reopen_status=125
  : > /out/reopen.log
fi
printf 'learn_exit_status=%s\nreopen_exit_status=%s\n' "$learn_status" "$reopen_status"
exit 0
''']
    completed = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               text=True, timeout=90)
    learn_log = (output / "learn.log").read_text(errors="replace") if (output / "learn.log").exists() else ""
    reopen_log = (output / "reopen.log").read_text(errors="replace") if (output / "reopen.log").exists() else ""
    status = dict(re.findall(r"(learn|reopen)_exit_status=(\d+)", completed.stdout))
    try:
        observed = candidates(learn_log)
        reopened_candidates = candidates(reopen_log)
        if len(observed) < 18 or not reopened_candidates:
            raise RuntimeError("candidate list was not observed in every phase")
        baseline = observed[0]
        committed = committed_text(learn_log)
        # Each full AUX page has nine candidates; use the first of the next page.
        same_session = observed[9]
        reopened = reopened_candidates[0]
    except RuntimeError as exc:
        # Preserve logs and report the actual observation; never manufacture a candidate.
        baseline = committed = same_session = reopened = None
        observation_error = str(exc)
    else:
        observation_error = None
    report = {
        "fresh_tmpfs": True,
        "same_container": True,
        "separate_processes": True,
        "exit_style": "quick-after-closeif",
        "baseline_first": baseline,
        "committed": committed,
        "same_session_first": same_session,
        "reopened_first": reopened,
        "learn_exit_status": int(status.get("learn", completed.returncode)),
        "reopen_exit_status": int(status.get("reopen", 125)),
        "learn_close_desktop": int("CloseDesktop result=1" in learn_log),
        "learn_close_if": int("CloseIF result=1" in learn_log),
        "reopen_close_desktop": int("CloseDesktop result=1" in reopen_log),
        "reopen_close_if": int("CloseIF result=1" in reopen_log),
    }
    if observation_error:
        report["observation_error"] = observation_error
    (output / "summary.json").write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n")
    print(json.dumps(report, ensure_ascii=False, indent=2))
    if report["learn_exit_status"] or report["reopen_exit_status"] or observation_error:
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
