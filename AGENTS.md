# Sunrail releases

For every new RC, follow [the release workflow](docs/Releases.md). Prepare the final version on `feature/unified-platformio` based on current `main`. Once Firmware and Field bench pass, verify that the tested commit reached `main` and GitHub published a beta prerelease containing all four profiles, the full ZIP and checksums. Resolve release failures and report the link, tests and C6 SHA-256 in the development thread without waiting for a separate publication request. Do not deploy firmware or change live equipment as part of releasing.
