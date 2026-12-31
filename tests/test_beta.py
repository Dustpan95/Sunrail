"""Offline beta workflow tests. No credentials, network calls or devices."""
import base64
from hashlib import md5, sha256
from io import BytesIO
import json
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import patch
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import beta
from package import PROFILES, pack
from variants import OPTIONS

SHA, OLD = "a" * 40, "b" * 40
TAG = "v0.8.0-rc10"
BRANCH = "feature/unified-platformio"


def firmware():
    files = {"BUILD.txt": b"build", "FLASHING.txt": b"instructions",
             "licenses/Sunrail-LICENSE.txt": b"license"}
    for name, (target, chip, slot, _) in PROFILES.items():
        app = bytearray(65536)
        app[:2] = b"\xe9\x01"
        app[12], app[23] = chip, 1
        app[32:36] = bytes.fromhex("3254cdab")
        app[64:76] = target
        app[80:80+len(name)] = name.encode()
        app[128:128+len(TAG)-1] = TAG[1:].encode()
        app[-32:] = sha256(app[:-32]).digest()
        parts = b"".join(struct.pack("<HBBII20x", 0x50aa, *row) for row in [
            (1, 2, 0x9000, 0x5000), (1, 0, 0xe000, 0x2000),
            (0, 16, 0x10000, slot), (0, 17, 0x10000 + slot, slot)])
        parts += b"\xeb\xeb" + b"\xff" * 14 + md5(parts, usedforsecurity=False).digest()
        files[f"{name}/Sunrail-{name}.sru"] = pack(app, name)
        files[f"{name}/FIRST-INSTALL-ONLY-{name}.bin"] = b"\xff"*0x8000 + parts.ljust(0x8000, b"\xff") + app
        for variant, (profile, stack) in OPTIONS.items():
            if profile == name:
                marker = f"sunrail-radio-{stack}\0".encode()
                image = app.copy()
                image[192:192+len(marker)] = marker
                image[-32:] = sha256(image[:-32]).digest()
                files[f"radio/Sunrail-{variant}.sru"] = pack(image, name)
    return files


def bundle(files):
    buffer = BytesIO()
    with ZipFile(buffer, "w") as archive:
        for name, data in files.items():
            archive.writestr(name, data)
        archive.writestr("SHA256SUMS", "".join(
            f"{sha256(d).hexdigest()}  {n}\n" for n, d in sorted(files.items())))
    return buffer.getvalue()


class Beta(unittest.TestCase):
    def setUp(self):
        self.files = firmware()
        self.raw = bundle(self.files)
        self.c6 = beta.digest(self.files["esp32-c6-victron/" + beta.C6])
        self.main = OLD
        self.head = SHA
        self.tag = TAG
        self.releases = [{"tag_name": "v0.8.0-rc9", "draft": False}]
        self.refs = []
        self.compare = "ahead"
        self.writes = []
        self.runs, self.jobs = [], {}
        self.corrupt_upload = False
        for i, (file, jobs) in enumerate(beta.JOBS.items(), 1):
            self.runs.append(dict(id=i, run_attempt=1, head_branch=BRANCH, head_sha=SHA,
                                  head_repository={"full_name": beta.REPO}, status="completed",
                                  conclusion="success", path=".github/workflows/"+file, event="push"))
            self.jobs[i] = [dict(name=name, conclusion="success") for name in jobs]
        self.event = dict(repository={"full_name": beta.REPO}, workflow_run=self.runs[0].copy())
        self.mock = patch.object(beta, "gh", side_effect=self.gh).start()
        self.addCleanup(patch.stopall)

    def gh(self, action, path, *args):
        if action == "release":
            self.assertEqual(path, "create")
            self.assertEqual(args[0], TAG)
            self.assertEqual(args[args.index("--target") + 1], SHA)
            for flag in ("--draft", "--prerelease", "--latest=false"):
                self.assertIn(flag, args)
            self.assertEqual(self.main, SHA)
            self.writes.append("draft")
            data = {Path(p).name: Path(p).read_bytes() for p in args[-6:]}
            self.assertEqual(set(data), {f"Sunrail-{p}.sru" for p in PROFILES} |
                             {f"Sunrail-{TAG}-all-profiles.zip", "SHA256SUMS.txt"})
            for line in data["SHA256SUMS.txt"].decode().splitlines():
                checksum, name = line.split("  ")
                self.assertEqual(checksum, sha256(data[name]).hexdigest())
            assets = [dict(name=n, digest=beta.digest(d)) for n, d in data.items()]
            if self.corrupt_upload:
                assets[0]["digest"] = "wrong"
            self.releases.append(dict(tag_name=TAG, draft=True, prerelease=True,
                                      target_commitish=SHA, id=5, assets=assets))
            return b""
        self.assertEqual(action, "api")
        path = path.removeprefix("repos/" + beta.REPO + "/")
        if path == "actions/artifacts/3/zip":
            return self.raw
        if path == "git/refs/heads/main":
            self.assertIn("force=false", args)
            self.assertIn("sha=" + SHA, args)
            self.main = SHA
            self.writes.append("promote")
            return b"{}"
        if path == "releases/5":
            for value in ("draft=false", "prerelease=true", "make_latest=false"):
                self.assertIn(value, args)
            self.releases[-1].update(draft=False, html_url="mock release")
            self.writes.append("publish")
            return json.dumps(self.releases[-1])
        if path.startswith("actions/runs?"):
            return json.dumps(dict(workflow_runs=self.runs))
        if path.startswith("git/matching-refs/tags/"):
            return json.dumps(self.refs)
        header = f'constexpr char Version[] = "{self.tag[1:]}";'
        endpoints = {
            "git/ref/heads/main": dict(object=dict(sha=self.main)),
            "git/ref/heads/" + BRANCH: dict(object=dict(sha=self.head)),
            "git/ref/tags/" + TAG: dict(object=dict(sha=SHA)),
            "compare/" + OLD + "..." + SHA: dict(status=self.compare),
            "contents/include/BuildProfile.h?ref=" + SHA: dict(content=base64.b64encode(header.encode()).decode()),
            "releases?per_page=100": [self.releases],
            "actions/runs/1/artifacts?per_page=100": dict(artifacts=[
                dict(id=i, name=n, digest=d, expired=False, workflow_run=dict(head_sha=SHA, id=1))
                for i, n, d in [(3, "Sunrail-all-profiles", beta.digest(self.raw)), (4, beta.C6, self.c6)]]),
            **{f"actions/runs/{i}/jobs?per_page=100": dict(jobs=j) for i, j in self.jobs.items()},
        }
        return json.dumps(endpoints[path])

    def test_both_success_then_duplicate_completion(self):
        self.assertTrue(beta.promote(self.event))
        self.event["workflow_run"] = self.runs[1]
        self.assertFalse(beta.promote(self.event))
        self.assertEqual(self.writes, ["promote", "draft", "publish"])

    def test_main_already_current(self):
        self.main = SHA
        for run in [*self.runs, self.event["workflow_run"]]:
            run["head_branch"] = "main"
        self.assertFalse(beta.promote(self.event))
        self.assertEqual(self.writes, ["draft", "publish"])

    def test_reject_pr_fork_and_other_branch(self):
        for change in (dict(event="pull_request"), dict(head_branch="random"),
                       dict(head_repository=dict(full_name="other/repo")), dict(conclusion="failure")):
            self.assertFalse(beta.promote(dict(self.event, workflow_run=dict(self.runs[0], **change))))
        self.mock.assert_not_called()

    def test_wrong_or_unfinished_peer_run(self):
        original = self.runs[1]
        for change in (dict(event="pull_request"), dict(head_sha=OLD), dict(head_branch="main"),
                       dict(status="in_progress"), dict(conclusion="failure"), dict(conclusion="cancelled")):
            self.runs[1] = dict(original, **change)
            self.assertFalse(beta.promote(self.event))
        self.assertFalse(self.writes)

    def test_newer_failed_attempt_beats_old_success(self):
        self.runs.append(dict(self.runs[0], id=42, conclusion="failure"))
        self.assertFalse(beta.promote(self.event))
        self.assertFalse(self.writes)

    def test_skipped_job(self):
        self.jobs[1][0]["conclusion"] = "skipped"
        with self.assertRaisesRegex(ValueError, "required checks"):
            beta.promote(self.event)
        self.assertFalse(self.writes)

    def test_stale_tip_or_divergence(self):
        self.head = OLD
        self.assertFalse(beta.promote(self.event))
        self.head = SHA
        self.compare = "diverged"
        with self.assertRaisesRegex(ValueError, "current main"):
            beta.promote(self.event)
        self.assertFalse(self.writes)

    def test_existing_tag_draft_and_older_rc(self):
        self.refs = [dict(ref="refs/tags/" + TAG)]
        with self.assertRaisesRegex(ValueError, "existing tag"):
            beta.promote(self.event)
        self.releases.append(dict(tag_name=TAG, draft=True))
        with self.assertRaisesRegex(ValueError, "draft"):
            beta.promote(self.event)
        self.releases[-1]["draft"] = False
        self.assertFalse(beta.is_new("v0.8.0-rc8"))
        self.assertFalse(self.writes)

    def test_non_rc(self):
        for self.tag in ("v1.0.0", "v0.8.0-rc0", "v0.8.0-rc08", "v0.8.0-dev"):
            self.assertFalse(beta.promote(self.event))
        self.assertFalse(self.writes)

    def test_upload_digest_mismatch_stays_draft(self):
        self.corrupt_upload = True
        with self.assertRaisesRegex(ValueError, "uploaded assets"):
            beta.promote(self.event)
        self.assertEqual(self.writes, ["promote", "draft"])

    def test_missing_mismatched_or_unsafe_files(self):
        path = "heltec-v3/Sunrail-heltec-v3.sru"
        missing = self.files.copy()
        missing.pop(path)
        for files in (missing, {**self.files, "../file": b"bad"},
                      {**self.files, path: self.files["esp32-c6-victron/" + beta.C6]},
                      {**self.files, path: self.files[path][:-1]}):
            self.raw = bundle(files)
            with self.assertRaises((ValueError, KeyError)):
                beta.promote(self.event)
        self.assertFalse(self.writes)

    def test_radio_assets_cannot_be_omitted_or_substituted(self):
        bad = self.files.copy()
        key = "radio/Sunrail-esp32-c6-victron-zigbee.sru"
        del bad[key]
        for variant in (bad, {**bad, key: self.files["esp32-c6-victron/" + beta.C6]}):
            self.raw = bundle(variant)
            with self.assertRaises((ValueError, KeyError)):
                beta.promote(self.event)
        self.assertFalse(self.writes)

    def test_package_digest_and_version(self):
        for args in [(TAG, "wrong", self.c6), (TAG, beta.digest(self.raw), "wrong"),
                     ("v0.8.0-rc11", beta.digest(self.raw), self.c6)]:
            with self.assertRaises(ValueError):
                beta.packages(self.raw, *args)


if __name__ == "__main__":
    unittest.main()
