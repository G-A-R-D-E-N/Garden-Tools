# Vanilla HKX test inputs

No game file is stored in this repository. `manifest.json` lists the vanilla Fallout 4 files the HKX tests use: the
archive entry, the archive that holds it, its size and its SHA-256. `Radicle/tests/support/hkx_vanilla.hpp` extracts
each one from the user's own archives when `FO4_DATA_DIR` points at a Fallout 4 `Data` folder; without it those tests
skip. `HkxVanillaRealData.ManifestMatchesPinnedBytes` checks every row's size and hash.

## Provenance

The selection and the measurements below were made for the retired `SaveFidelityCorpusTests` (the no-op save
regression) and `symrm nullsave`. They are a record of that work; the tools named here are no longer in use.

| Field | Value |
|---|---|
| Source install | pristine, unmodded: base game and all DLC |
| Base archive | `Data/Fallout4 - Animations.ba2` (version 1, 29,716 entries) |
| DLC archive | `Data/DLCCoast - Main.ba2` (`DLCCoast` = DLC03) |
| Extraction | `symrm extract <archive> <path> <dir> --tree` (preserves archive paths) |
| Verification | `symrm nullsave`, `symrm packfile` and `symrm relayout` against the whole extracted pool |

In Fallout 4 every `.hkx` (behaviours, skeletons and animations) lives in `Fallout4 - Animations.ba2` and the DLC
`- Main.ba2` files; the `- Meshes.ba2` archive holds `.nif`, `.bto` and `.ssf` only.

The corpus manifest and this note started as copies of those under `BGS/tools/tests/fixtures/vanilla/`. The Turret
rows are the four files that were in `BGS/tools/symrm/samples`.

## Why these eleven files

Selection targets layout diversity within the vanilla corpus (#195 feasibility pass). Every vanilla FO4 packfile
carries the same three sections (`__classnames__`, `__types__`, `__data__`, version 11, layout `8 1 0 1`, 8-byte
pointers), so the diversity is in content and scale. Paths are under `Meshes/Actors/`:

| File | Kind |
|---|---|
| `Character/Behaviors/WeaponBehavior.hkx` (1.1 MB) | largest character behaviour; heavy `hkbBehaviorGraph` state machine |
| `Character/Behaviors/RaiderRootBehavior.hkx` | the player-character root behaviour |
| `Character/Behaviors/Locomotion_8wayBlend.hkx` | 8-way blend trees (`hkbBlenderGenerator`) |
| `Character/Behaviors/SingleAnimFurniture.hkx` | minimal single-animation behaviour |
| `Character/Behaviors/SyncedAnimBehavior.hkx` | synced-animation behaviour |
| `RadRoach/Characters/RadRoachCharacter.hkx` | small creature behaviour |
| `RadRoach/Animations/TurnLeft90.hkx` | creature animation (`hkaSplineCompressedAnimation` container) |
| `Character/Animations/Paired/PairedKill2HMBashKneeAndHead_AttackerLead.hkx` | lossless-compressed paired kill animation (`hkaLosslessCompressedAnimation`) |
| `DLC03/RadChicken/Behaviors/CritterRootBehavior.hkx` | DLC critter behaviour (RadRabbit ships the identical file, kept once) |
| `Character/CharacterAssets/skeleton.hkx` | character skeleton (`hkaSkeleton` in `hkaAnimationContainer`) |
| `Character/CharacterAssets/Hair/Female/FemaleHair04.hkx` | cloth hair FK file |

`CritterRootBehavior.hkx` comes from Far Harbor, so the full set needs that DLC. The manifest also lists the Turret
idle clip, the mounted and standing skeletons and the mounted mesh.

## Fidelity contract (per file, in `manifest.json`)

The no-op save measured was `NativeSave.Apply(bytes, emptyPlan)`, the serialization the retired app wrote for an
unchanged document (`Read → NativeLayout.RequireWritable → signature check → FixupOrder.Reorder → Rebuild`). Rows
without the field (the Turret files) make no claim. No current test reads the field.

* **`byte`**: the no-op save is byte-identical to the source. Every behaviour and animation in the extracted pool
  (130 of 160 files, including all 44 character behaviours and all 33 DLC behaviours) round-trips byte-identically,
  so this is the default expectation for canonical FO4 files.
* **`structural`**: a legal rebuild re-lays the layout while preserving the object graph. Skeleton files (the
  character and radroach `skeleton.hkx`, plus all 28 hair/FK files under pure re-layout) rebuild byte-differently
  because `FixupOrder.Reorder` strips 0xFF filler from fixup tables, shifting pointer values. The XML rendering of
  the saved file is identical to the source (checked with `symrm nullsave`), so the contract is: same class names,
  same instances, clean signatures, identical XML.
* **`refused`**: the save path refuses the file cleanly. The hair/FK files carry `hcl*` (cloth) classes that build
  did not define; `NativeSave.Apply` threw before touching any bytes, and no bytes came out.

## Step-0 measurement (2026-08-28)

Across the full extracted pool (160 files from base and DLC03):

```
160 file(s): 130 saved byte-identically, 2 differed, 28 refused
```

The 2 differed files are the two `skeleton.hkx` files (both re-lay the fixup tables, XML identical); the 28 refused
are the hair/FK cloth files. `symrm packfile` (pure `Read → Rebuild`, no fixup reorder) round-trips all 160
byte-identically, which isolates the fixup canonicalization as the only source of byte drift.

The lossless-class member (`PairedKill2HMBashKneeAndHead_AttackerLead.hkx`) was located by scanning the character
animation subtree (6,468 files) for the `hkaLosslessCompressedAnimation` class name; it reads as lossless under
BGS's own reader and round-trips byte-identically. A 4-byte-layout fixture is not available in PC vanilla data
(console only), so the corpus's pointer-width coverage stays with the 8-byte layout plus the synthetic 4-byte cases
exercised in `symrm` self-tests.

## Adding a file

Extract it from your own archives, then add a row with its archive, entry path, size and SHA-256. Do not commit the
file.

## History

Commits before this change contain the game files themselves, under `Radicle/tests/fixtures/hkx/`.
