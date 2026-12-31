# OPPO K9 Pro kernel modules

Out-of-tree drivers for PEYM00 (ossi, MT6893), LineageOS 24.0 and ACK 7.3.
This repository provides the board adaptation and pins the source files it
reuses. The device tree builds the modules with the same kernel configuration
and toolchain as the rest of the system.

## Assemble

Use a case-sensitive Linux filesystem with symlinks, Git, Python 3.11 or
later and GNU patch. Run this from the repository root with `WORK` set to
the absolute build workspace path. Keep this checkout outside that workspace.
Skip the clone loop when those exact revisions have already been checked out.

```bash
set -eu
: "${WORK:?set WORK to the absolute workspace path}"
mkdir -p "$WORK"
python3 restore.py --check
while read -r path revision remote; do
    git clone --no-checkout "$remote" "$WORK/$path"
    git -C "$WORK/$path" checkout --detach "$revision"
done < sources.tsv
python3 restore.py --headers "$WORK"
python3 restore.py "$WORK"
python3 restore.py --verify "$WORK"
```

The main kernel repository supplies `kernel_ossi_mainline/ossi-7.3/common`.
The command above adds `modules` and `midgard` next to `common`. Both output
paths must be absent. The installer stages all files before moving either
directory into place. For a new revision use a fresh workspace. Keep both
upstream working trees available throughout Kbuild.

Follow the [build guide](https://github.com/dingdang66686/android_manifest_ossi/blob/lineage-24.0/BUILD.md) for the Android build.
The device repository's `ack/modules.sh` defines build order and symbol
dependencies. Its `ack/kernel.sh` handles the GPU selection. The standalone
board AUXADC module belongs in Recovery. Android registers the same provider
inside the modem driver. Do not load both providers in one kernel.

## Verify and maintain

- `python3 restore.py --check` checks the local manifest structure without
  the upstream trees. It does not download anything.
- `--headers WORK` verifies the checked-out header bytes used directly by
  the A317r4 Kbuild run. A checkout with broken symlinks may pass import
  verification and still fail this check.
- `--verify WORK` replays pinned imports and compares all required outputs
  without modifying them. It ignores additional files in the assembled tree.
- Add board files under `modules/` or `midgard/` to Git before restoring.
  In a clone the assembler reads only indexed paths, including pending edits.
  A source archive should contain only the exported files.
- [Source origins and licenses](NOTICE.md) describe the inputs and adapted
  code. Preserve the upstream notices. Review dependencies and the contents
  of the assembled tree separately before distributing a build.

## Manifest formats

All records are tab-separated with one file per line.

| File | Fields |
| --- | --- |
| [sources.tsv](sources.tsv) | Directory name, upstream commit, clone URL |
| [imports.tsv](imports.tsv) | Output path, source tree, path at the pinned commit, Git blob ID |
| [transforms.tsv](transforms.tsv) | Imported path, transformation, expected final SHA-256 |
| [headers.tsv](headers.tsv) | Source tree, working-tree path used by Kbuild, Git blob ID of the resolved header |

Git supplies the import bytes directly from the pinned commit. Most files
are copied exactly. For `lf` entries the importer normalizes CRLF to LF.
For `patch` entries it applies `patches/<output path>.diff` with zero fuzz.
`lf+patch` runs both steps in that order. Each transformed file must match
its final hash. To update a dependency, review changes in both import and
external header lists, regenerate the affected diffs against the new input
bytes, then compare the restored trees and rebuild the modules.

## Offline tests

Run these from the module repository itself. They require no handset, Android
checkout, proprietary packages or network. The replay tests use a native Linux
C compiler with `-std=gnu2x` support. Set `CC` to select GCC or Clang.

```sh
python3 restore.py --check
python3 tests/test_restore.py
bash tests/host.sh
```

The Python tests exercise a synthetic Git checkout, including wrong commits,
changed blobs, header drift, failed transforms, path collisions and existing
output. The C tests replay CPUHVFS, the calibration partition reader, speaker
switching and the modem audio interface against simulated hardware. They
check the driver's compiled logic and cannot measure hardware performance.
