# Experimental Switch setup

The Switch version is experimental. It has been tested in emulation; physical
Switch performance remains unverified.

## Requirements and preparation

Preparing the private Switch SD layout requires **devkitA64 GCC 16.1.0** in a
path **without spaces**, CMake, Ninja, Python 3.11+, and your supported
decrypted USA or European ROM.

```sh
python3 tools/native/switch/prepare.py \
  --kit /path/to/switch-kit/kit.json \
  --sdk /path/to/devkitPro \
  --rom /path/to/your-game.3ds \
  --work-dir /path/to/new-switch-work \
  --output /path/to/new-switch-sd
```

Add `--randomizer` to include both normal gameplay and Randomizer (run files can
be imported/exported from `sdmc:/switch/oot3dre/randomizer/transfer/`), and add
`--mobile-textures /path/to/mobile-textures` to include a mobile texture pack.
All inputs and optional dependencies are validated before compilation starts.

Always launch the prepared NRO via **full-memory homebrew launching** (hold R
while launching an installed title; applet mode does not have enough memory).

## Optional custom textures

**Use the mobile version of Henriko's texture pack for Switch.** Its smaller
textures are better suited to the Switch's available memory than the desktop
pack. Supply your own copy; no texture pack is included in the download.

During desktop preparation, select the extracted mobile pack. It is copied to
`switch/oot3dre/textures` on the prepared SD layout. Keep its directory structure
intact. In the game, open **Minus → Graphics → Use custom textures** to enable it.
Use **Reload** after replacing the pack's files.

The bundled HD dialogue fonts work independently of the texture pack. A title
screen's “4K” label is not a reliable check that all replacements are loading.

Keep **30 FPS** as the default. **60 FPS** is an experimental interpolation option.

## Player models

Optionally add `--child-model /path/to/child.pak`, `--adult-model /path/to/adult.pak`, or both to the preparation command. These accept human-rig OoT PAKs or ZOBJs. Conversion requires NumPy 2.3.2 (`python3 -m pip install numpy==2.3.2`) in the Python environment running preparation.

Models are included only in your private prepared game. Omit a model option to use Original Link for that age. Export a new prepared game to change models; retain your existing SD-card saves and settings. Package scripts, custom animations, and sounds are not imported.
