"""Promote tested Sunrail RCs. Run only from the default branch's workflow_run."""
import base64
from hashlib import sha256
from io import BytesIO
import json
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory
from urllib.parse import urlencode
from zipfile import ZipFile

from variants import OPTIONS, validate
from package import HEADER, PROFILES, check_layout, pack

REPO = "Dustpan95/Sunrail"
BRANCHES = ("feature/unified-platformio", "main")
JOBS = {
    "build.yml": {"beta-tests", "victron-editor", "platformio", "backup", "gateway", "wireless", "bundle"} |
                 {f"radio ({profile}, {mode})" for profile, mode in OPTIONS.values()},
    "bench.yml": {"readers (wroom)", "readers (waveshare)", "readers (pico2w)", "simulated"},
}
C6 = "Sunrail-esp32-c6-victron.sru"
RC = re.compile(r"v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)-rc([1-9][0-9]*)")


def gh(*args):
    return subprocess.check_output(["gh", *args])


def api(path, *args):
    return json.loads(gh("api", f"repos/{REPO}/{path}", *args))


def tip(branch):
    return api(f"git/ref/heads/{branch}")["object"]["sha"]


def tested(branch, sha):
    """Either workflow may finish last. Require green push runs for the same tip."""
    query = urlencode(dict(branch=branch, head_sha=sha, event="push", per_page=100))
    runs = api(f"actions/runs?{query}")["workflow_runs"]
    verified = {}
    for filename, required in JOBS.items():
        run = max((r for r in runs if r["path"] == ".github/workflows/" + filename
                   and r["head_sha"] == sha and r["head_branch"] == branch
                   and r["event"] == "push" and r["head_repository"]["full_name"] == REPO),
                  key=lambda r: r["id"], default=None)
        if not run or run["status"] != "completed" or run["conclusion"] != "success":
            return None
        jobs = api(f"actions/runs/{run['id']}/jobs?per_page=100")["jobs"]
        if not required <= {j["name"] for j in jobs if j["conclusion"] == "success"}:
            raise ValueError(f"Missing or skipped required checks in {filename}")
        verified[filename] = (run["id"], run["run_attempt"])
    return verified


def candidate(sha):
    encoded = api(f"contents/include/BuildProfile.h?ref={sha}")["content"]
    versions = re.findall(r'^[ \t]*constexpr char Version\[\] = "([^"]+)";[ \t]*$',
                          base64.b64decode(encoded).decode(), re.M)
    if len(versions) != 1:
        raise ValueError("Expected one firmware version")
    tag = "v" + versions[0]
    return tag if RC.fullmatch(tag) else None


def releases():
    pages = api("releases?per_page=100", "--paginate", "--slurp")
    return [r for page in pages for r in page]


def is_new(tag):
    number = tuple(map(int, RC.fullmatch(tag).groups()))
    for release in releases():
        match = RC.fullmatch(release["tag_name"])
        if release["draft"]:
            if release["tag_name"] == tag:
                raise ValueError("Existing draft needs review before retry")
        elif match and tuple(map(int, match.groups())) >= number:
            return False
    if any(r["ref"] == f"refs/tags/{tag}" for r in api(f"git/matching-refs/tags/{tag}")):
        raise ValueError(f"Refusing to reuse existing tag {tag}")
    return True


def digest(data):
    return "sha256:" + sha256(data).hexdigest()


def packages(raw, tag, archive_digest, c6_digest):
    """Read bytes only. Never extract paths or execute files from a build."""
    if digest(raw) != archive_digest or len(PROFILES) != 4:
        raise ValueError("Unexpected archive digest or board count")
    with ZipFile(BytesIO(raw)) as archive:
        entries = archive.infolist()
        if len(entries) > 200 or sum(info.file_size for info in entries) > 64 * 1024**2:
            raise ValueError("Oversized firmware bundle")
        files = {}
        for entry in entries:
            name = entry.filename
            if (name in files or set(name.split("/")) & {"", ".", ".."}
                    or "\\" in name or not name.isprintable()):
                raise ValueError("Invalid archive path")
            files[name] = archive.read(entry)
    manifest = files.pop("SHA256SUMS")
    expected = "".join(f"{sha256(data).hexdigest()}  {name}\n" for name, data in sorted(files.items()))
    if manifest != expected.encode():
        raise ValueError("Archive manifest mismatch")
    for name in ("BUILD.txt", "FLASHING.txt", "licenses/Sunrail-LICENSE.txt"):
        if not files.pop(name):
            raise ValueError(f"Missing {name}")
    assets = {}
    for profile in PROFILES:
        name = f"Sunrail-{profile}.sru"
        ota = files.pop(f"{profile}/{name}")
        image = files.pop(f"{profile}/FIRST-INSTALL-ONLY-{profile}.bin")
        app = ota[HEADER.size:]
        if (pack(app, profile) != ota or tag[1:].encode() + b"\0" not in app
                or image[0x10000:] != app or image[0x9000:0xe000] != b"\xff" * 0x5000):
            raise ValueError(f"Mismatched firmware for {profile}")
        check_layout(image[0x8000:0x9000], profile)
        assets[name] = ota
    if tuple(map(int, RC.fullmatch(tag).groups())) > (0,8,0,7):
        validate(files, tag)
    if any(not re.fullmatch(r"licenses/[^/]+", name) for name in files):
        raise ValueError("Unexpected archive entry")
    if digest(assets[C6]) != c6_digest:
        raise ValueError("C6 standalone OTA differs from the bundle")
    assets[f"Sunrail-{tag}-all-profiles.zip"] = raw
    assets["SHA256SUMS.txt"] = "".join(
        f"{sha256(data).hexdigest()}  {name}\n" for name, data in assets.items()).encode()
    return assets


def download(run_id, sha, tag):
    artifacts = api(f"actions/runs/{run_id}/artifacts?per_page=100")["artifacts"]

    def artifact(name):
        matches = [a for a in artifacts if a["name"] == name and not a["expired"]
                   and a["workflow_run"]["head_sha"] == sha and a["workflow_run"]["id"] == run_id]
        if len(matches) != 1:
            raise ValueError(f"Expected exactly one {name} artifact for {sha}")
        return matches[0]

    bundle, direct = artifact("Sunrail-all-profiles"), artifact(C6)
    raw = gh("api", f"repos/{REPO}/actions/artifacts/{bundle['id']}/zip")
    return packages(raw, tag, bundle["digest"], direct["digest"])


def notes(tag, checks):
    url = f"https://github.com/{REPO}"
    lines = [
        f"[What changed]({url}/blob/{tag}/README.md) · [Installation and recovery]({url}/blob/{tag}/docs/Updates.md)",
        "", "Use **Settings → Firmware & updates** with the exact profile installed on your board.",
        "", "| Profile | OTA file |", "| --- | --- |",
        *(f"| {p} | `Sunrail-{p}.sru` |" for p in PROFILES), "",
        "The ZIP contains first-install images, standard OTA packages and optional radio builds in `radio/`. "
        f"[Radio selection and pairing]({url}/blob/{tag}/docs/Wireless.md). "
        "It also includes license notices and instructions. "
        "`SHA256SUMS.txt` covers all five downloads.", "",
        f"[Firmware checks]({url}/actions/runs/{checks['build.yml'][0]}) · "
        f"[Field bench checks]({url}/actions/runs/{checks['bench.yml'][0]})",
        "", "Automated builds and simulations do not establish live hardware validation.",
    ]
    return "\n".join(lines)


def publish(tag, sha, checks, assets):
    with TemporaryDirectory() as tmp:
        paths = []
        for name, data in assets.items():
            path = Path(tmp) / name
            path.write_bytes(data)
            paths.append(str(path))
        gh("release", "create", tag, "--repo", REPO, "--target", sha,
           "--draft", "--prerelease", "--latest=false", "--title",
           f"Sunrail {tag[1:]} — Beta release candidate", "--notes", notes(tag, checks), *paths)
    draft, = [r for r in releases() if r["tag_name"] == tag]
    expected = {name: digest(data) for name, data in assets.items()}
    if (not draft["draft"] or not draft["prerelease"] or draft["target_commitish"] != sha
            or len(draft["assets"]) != len(expected)
            or {a["name"]: a["digest"] for a in draft["assets"]} != expected):
        raise ValueError("Draft target or uploaded assets differ from the tested release")
    result = api(f"releases/{draft['id']}", "-X", "PATCH", "-F", "draft=false",
                 "-F", "prerelease=true", "-f", "make_latest=false")
    if (result["draft"] or not result["prerelease"]
            or api(f"git/ref/tags/{tag}")["object"]["sha"] != sha):
        raise ValueError("Check published prerelease and tag")
    print(result["html_url"])


def promote(event):
    run = event["workflow_run"]
    branch, sha = run["head_branch"], run["head_sha"]
    if (event["repository"]["full_name"] != REPO or run["head_repository"]["full_name"] != REPO
            or run["event"] != "push" or run["conclusion"] != "success"
            or branch not in BRANCHES or not re.fullmatch("[0-9a-f]{40}", sha)
            or tip(branch) != sha):
        print("Ignoring an ineligible or superseded build.")
        return False
    checks = tested(branch, sha)
    if not checks:
        print("Waiting for both push workflows to pass on this revision.")
        return False
    tag = candidate(sha)
    if not tag:
        print("This build is not a release candidate.")
        return False
    assets = download(checks["build.yml"][0], sha, tag)
    print(f"Verified all four {tag} packages and the first-install images.")
    if not is_new(tag):
        print("This RC or a newer one is already published. No changes.")
        return False
    main = tip("main")
    if main != sha and api(f"compare/{main}...{sha}")["status"] != "ahead":
        raise ValueError("Candidate must include current main")
    if tested(branch, sha) != checks or tip(branch) != sha or tip("main") != main:
        raise ValueError("Checks or branch heads changed during verification")
    if main != sha:
        api("git/refs/heads/main", "-X", "PATCH", "-f", f"sha={sha}", "-F", "force=false")
    if tip("main") != sha:
        raise ValueError("main is not at the tested revision")
    publish(tag, sha, checks, assets)
    return main != sha


if __name__ == "__main__":
    if os.environ.get("GITHUB_EVENT_NAME") != "workflow_run" or os.environ.get("GH_REPO") != REPO:
        raise SystemExit("Requires a Sunrail workflow_run")
    event = json.loads(Path(os.environ["GITHUB_EVENT_PATH"]).read_bytes())
    if promote(event):
        with open(os.environ["GITHUB_OUTPUT"], "a") as output:
            print("promoted=true", file=output)
