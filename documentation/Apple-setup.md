# iOS and Apple TV setup

The unsigned iOS and tvOS downloads do not contain a prepared game. Signing and installing the download alone is not enough to play. Prepare your own supported ROM on a Mac first.

You need a Mac with Xcode, CMake, and Ninja; the Mac release; the unsigned IPA for your device; a decrypted **USA or European Ocarina of Time 3D ROM**; and your own installed signing certificate and provisioning profile. The profile must permit the app identifier and device platform.

1. Extract the Mac release (`Ocarina ReTuned.app`).
2. Run the Mac toolkit’s `prepare_apple_app.py` with the paths below. `--kit`, `--host`, and `--controller-db` are detected automatically inside `Ocarina ReTuned.app`, and `--template` accepts the unsigned `.ipa` directly (or an extracted `Payload/OcarinaReTuned.app` folder). Choose a new, empty work folder and a new output filename. Use `ios` for iPhone/iPad or `tvos` for Apple TV. All inputs, signing profiles, models, and texture packs are validated before compilation starts.
3. Install the resulting prepared IPA using your signing/install tool. If it signs the app again, it must retain and sign the embedded frameworks as well.

The preparation command has this form. Replace the example paths with your own; `--identity` is the SHA-1 identifier of your installed certificate, not its password.

```sh
APP="/Applications/Ocarina ReTuned.app"
KIT="$APP/Contents/Resources/setup"
"$KIT/python/bin/python3" "$KIT/project/tools/native/prepare_apple_app.py" \
  --rom "/path/to/your-game.3ds" \
  --data-root "/path/to/new-apple-work-folder" \
  --template "/path/to/Ocarina-ReTuned-1.0.0-iOS-Unsigned.ipa" \
  --provisioning "/path/to/your.mobileprovision" \
  --identity "YOUR_CERTIFICATE_SHA1" \
  --platform ios \
  --output "/path/to/Ocarina-ReTuned-Prepared.ipa"
```

To bundle an extracted texture pack (especially for Apple TV), add `--texture-pack "/path/to/0004000000033500"` (the 16-hex Title ID folder containing `pack.json`).

To include Randomizer, add `--randomizer` to the command. This prepares both game modes from your ROM on the Mac. Choose **Start Game** for your normal saves or **Randomizer** to create, continue, import, or export a seed on the device.

To include player-model PAKs, add `--child-model "/path/to/child.pak"`, `--adult-model "/path/to/adult.pak"`, or both. The Mac release includes the converter. Omit a model option to keep Original Link for that age.

Run the script with `--help` to see all options. Preparation compiles the game for your device and can take several minutes. Keep the resulting IPA private: it contains your game data.

When updating, keep the same app identifier and compatible signing identity. Do not delete the installed app to troubleshoot, because that can remove local saves. The public downloads do not enable iCloud sync.

### Increased texture memory on tvOS

The 2026 Apple TV 4K running tvOS 27.3 or later can use a larger HD texture cache when the app receives additional process memory. Enable **Increased Memory Limit** for your app in your Apple developer signing configuration and regenerate the provisioning profile if needed. The private IPA preparation command retains the Boolean entitlement `com.apple.developer.kernel.increased-memory-limit` when the profile authorizes it. The unsigned tvOS app includes a neutral `tvOS-Memory.entitlements` request. If you re-sign the IPA, merge that request with the other authorized signing entitlements.

The app measures available process memory while running. It adjusts the cache within that allowance and reserves memory for gameplay and rendering. Earlier hardware, unsupported software, and apps with insufficient process-memory allowance retain the existing cache limits.

On Apple TV, ordinary in-game saves also have a small local recovery copy outside the purgeable game cache. Missing save files are restored at launch without replacing existing progress. This does not cover save states or texture packs, and uninstalling the app removes the recovery copy.

## Startup messages

- **APPLE-1:** No prepared game was found. Complete Mac preparation first.
- **APPLE-2:** Setup files are incomplete or invalid. Prepare a new IPA.
- **APPLE-3:** The generated game framework is missing. Check that your signing tool retained it.
- **APPLE-4:** Local setup files could not be read or written. Check free storage and restart the app.
- **APPLE-5:** The runtime reported a startup error. Report your device, OS version, signing tool, and whether Mac preparation completed.

A black screen before any message may be a different failure. Include the same details when reporting it; these checks cannot diagnose failures that occur before the app starts.
