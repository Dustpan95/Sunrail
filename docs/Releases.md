# Sunrail beta releases

Every new release candidate goes to `main` and GitHub Releases automatically after testing. This applies to the four unified profiles. The legacy field readers remain separate. Publishing never connects to a device.

## Preparing a candidate

1. Start from current `main` on `feature/unified-platformio`. Finish the code, tests and README release notes there. Keep the existing version while work is in progress.
2. In the final candidate commit, set `sunrail::Version` in [BuildProfile.h](../include/BuildProfile.h) to a new `MAJOR.MINOR.PATCH-rcN` with a positive integer N. Push the branch. No tag, manual release or separate approval is needed.
3. Check [Sunrail beta](https://github.com/Dustpan95/Sunrail/actions/workflows/beta.yml) and the [published assets](https://github.com/Dustpan95/Sunrail/releases). Record the source commit, run links and C6 SHA-256 in the development thread. Keep the branch at the candidate until publication completes.

The same checks cover a new RC already on `main`. Pull requests, forks and other branches cannot trigger publication. An ordinary commit carrying an already published version does not move a tag or replace a release. Install workflow changes on the default branch before preparing a new RC. GitHub's built-in token cannot promote changes to workflow files.

## What the automation checks

[Sunrail beta](../.github/workflows/beta.yml) runs when either **Firmware** or **Field bench** succeeds. The first completion usually waits for its peer. The last completion checks the latest push runs for both workflows at the exact branch tip, including all required jobs. Only the trusted default branch supplies the publishing code.

[The publisher](../tools/beta.py) verifies the build archive digest, every internal checksum, all four profile identities, chips, partition tables, embedded versions and matching first-install images. The C6 file must also match its standalone CI artifact. Starting with rc8 the Firmware matrix also compiles the three optional [wireless images](Wireless.md). The bundle job checks the dashboard, board ID, image digest, version, radio identity and slot size before merging them under `radio/` and recalculating the manifest. The release validator requires all three. The publisher never recompiles the binaries.

The publisher fast-forwards `main` without force, then stages a draft at that commit. It checks all six GitHub asset digests before publishing the beta. Each release includes four profile-specific OTA packages, the original all-profiles ZIP and `SHA256SUMS.txt`. The beta leaves the stable Latest designation alone. After promotion the workflow refreshes the Pages demo.

## Failure and retry

- If a test fails, correct the code and push the candidate again. For a transient failure, rerun the failed job on the same revision. Rerunning the beta workflow also rechecks both push runs.
- If the candidate is behind or diverged from `main`, integrate current main and retest. The publisher never force-pushes.
- A pre-existing tag or conflicting draft stops publication. If upload verification fails, the tested commit may already be on `main`. Inspect the draft and compare its target and assets with the successful Firmware run before resolving it. The workflow never overwrites a released beta.
- Run `python3 tests/test_beta.py -v` locally to simulate the GitHub API and firmware bundles without credentials or hardware.
