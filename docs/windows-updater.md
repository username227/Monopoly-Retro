# Windows updates

The installed Windows x64 GUI checks the public GitHub Releases API in the background at startup. Help > Check for Updates also checks on demand; Help > Toggle automatic updates changes the saved preference. Portable copies and Linux do not perform integrated updates. Stable builds accept only newer stable releases; beta builds accept newer betas or stable releases.

The application accepts only published releases with an exact `Monopoly-Retro-Setup-x64.exe` asset, a GitHub-provided SHA-256 digest, a matching repository download URL and an expected length of at most 128 MiB. It verifies size and digest both at download and before launch. These are integrity checks tied to the trusted GitHub release account, not Authenticode signatures. Network errors, invalid metadata, hash mismatch, canceled prompts or failed recovery saves prevent launch. The background check is silent on network failure unless requested manually.

The player confirms download and installation separately. An active unsaved game is saved to a new manual recovery save at a safe gameplay boundary before setup is launched; no existing save is deliberately overwritten. The updater validates the existing per-user registry installation path. The installer waits for the retiring application, does not close other applications, upgrades the existing directory, and restarts the GUI on success. Settings, profiles, history and saves remain in the user data directory.

For a beta build configure `-DPROPERTY_GAME_VERSION_SUFFIX=-beta.1` (the current default); increment it to `-beta.2` for the next beta. For stable use an empty suffix. The release tag must match the configured version, with optional leading v. Extract the Windows installer CI artifact and attach the actual EXE and SHA256SUMS to the versioned GitHub release, not the Actions ZIP. GitHub must report the installer asset digest. CI verifies package, installation, upgrade, restart and removal without contacting a published release. Actual end-to-end online delivery should be verified between the first two public betas.

No pre-release is published by the workflow. Unsigned installers may be flagged by Windows SmartScreen.
