# CarWith to Tesla

[English](README.md) · [简体中文](README.zh-CN.md)

**Native Xiaomi CarWith (ICCOA CarLink) projection on an Intel Atom Tesla — wired or wireless, on the car's own screen.**

<p>
  <img alt="Platform: Tesla Intel Atom / MCU2" src="https://img.shields.io/badge/platform-Tesla%20Intel%20Atom%20(MCU2)-d97706">
  <img alt="Verified firmware: 2026.2.11" src="https://img.shields.io/badge/verified%20firmware-2026.2.11-2563eb">
  <img alt="Reference vehicle: 2021 Model 3" src="https://img.shields.io/badge/reference%20vehicle-2021%20Model%203-b91c1c">
  <img alt="License: GPL-3.0" src="https://img.shields.io/badge/license-GPL--3.0-16a34a">
  <img alt="Root method: not provided" src="https://img.shields.io/badge/root%20method-not%20provided-475569">
</p>

> [!IMPORTANT]
> **Verified reference environment:** a **2021 Tesla Model 3**, **Intel Atom (MCU2)** infotainment computer, firmware **2026.2.11**.
> Other model years, models, hardware revisions, firmware versions and phones have **not** been validated — self-test at your own risk. AMD Ryzen / MCU3 cars are not supported by this codebase's offsets.
>
> **Root:** this project requires an already authorized root/SSH environment on your own vehicle. It **does not provide any root method** — no exploit, no privilege-escalation walkthrough, no keys, no root-service setup instructions.
>
> **Project status:** an experimental, reverse-engineering research snapshot (`v0.1.0`). Read [Compatibility & limitations](#compatibility--limitations) before doing anything.

CarWith to Tesla is a **car-side receiver** for Xiaomi's CarWith (ICCOA CarLink) projection protocol. It runs directly on the Intel Atom infotainment unit: the phone connects over USB or a 5 GHz Wi-Fi link advertised by the car, the car decodes the phone's H.264 video on the Intel VAAPI engine, plays AAC audio through the car's ALSA sinks, and injects touch input back to the phone. The UI is integrated into Tesla's QtCar interface as native launcher entries (`CarWith` and `CW Settings`).

No additional display, dongle, computer, or phone-side patch is part of this repository. This repository contains **the car-side implementation only**.

---

## Interface previews

> **Preview note:** these images are offline renderings of the current UI drawing code in [`src/stage4/carwith_view4.c`](src/stage4/carwith_view4.c), produced for documentation. They are **not in-car photographs**; real colours, sizes, language and visible state depend on the vehicle firmware and live connection. Device names shown here are generic placeholders.

<table>
  <tr>
    <td width="50%" align="center"><img src="docs/images/preview-home-dark.png" alt="CarWith home screen waiting for a phone (night mode)"></td>
    <td width="50%" align="center"><img src="docs/images/preview-settings-dark.png" alt="CW Settings — wireless connection (night mode)"></td>
  </tr>
  <tr>
    <td align="center"><sub>Home: waiting for wired USB or 5 GHz wireless CarWith</sub></td>
    <td align="center"><sub>Connectivity settings: BLE advertising, 5 GHz SoftAP, repair, paired device</sub></td>
  </tr>
  <tr>
    <td width="50%" align="center"><img src="docs/images/preview-settings-advanced.png" alt="CW Settings — advanced functions (day mode)"></td>
    <td width="50%" align="center"><img src="docs/images/preview-settings-keypad.png" alt="On-screen numeric keypad for changing the hotspot password"></td>
  </tr>
  <tr>
    <td align="center"><sub>Advanced functions, opt-in reversible vehicle tweaks and one-click undo</sub></td>
    <td align="center"><sub>On-screen numeric keypad for the hotspot password</sub></td>
  </tr>
</table>

Additional previews: [home — day mode](docs/images/preview-home-light.png). The interface text is Chinese because the tested firmware/UI is Chinese.

---

## Features

### 1. Wired USB projection
- Car-side **ICCOA CarLink over USB AOA** receiver; the phone is driven by the car's USB host path with `libusb`.
- USB port rate-limit / cooldown protection, plus a **Re-probe USB phone** button on the home screen.
- Automatically switches to a plugged-in USB phone even while waiting in wireless standby.

### 2. 5 GHz wireless projection
- The car advertises a **BLE UnionShare / CarWith service** (`BSA · 0xFCFB`) carrying the hotspot credentials, so a compatible phone can discover the car.
- Built-in **5 GHz SoftAP** on `cw0` (`TeslaCW-5G`, channel 149 / 5745 MHz) with a built-in DHCP server.
- Optional **Internet sharing** from the car's cellular link. Forwarding is confined to dedicated chains (`CARWITH_AP`, `CARWITH_FWD`, `CARWITH_NAT`); the vehicle-side `192.168.90.0/24` network is explicitly blocked.
- Watchdogs recover a dropped hotspot, reset stalled Bluetooth advertising, detect a silently dead wireless peer, and fall back to re-advertising.
- **One-click repair**, **cancel pairing**, and configurable auto-reconnect help recover a weak connection without rebooting the car.
- First-pairing PIN displayed by the UI is `123456`.
- Default hotspot passphrase in the open-source build is **`246813579`** — a public placeholder. **Change it in `CW Settings` before enabling the hotspot.** The original author-specific passphrase is not included.

### 3. Video pipeline
- RTP / MPEG-TS H.264 stream from the phone is decoded with FFmpeg through **Intel VAAPI** (`iHD`), with a software fallback path when VAAPI is unavailable.
- Decoded frames go to a native X11 Pixmap and are composited with the Intel XRender path for the active window geometry.
- Split and fullscreen layouts use native aspect-ratio fitting (no stretching), including rounded-corner masking in split mode.
- Fullscreen and split canvases are selected in settings; the change reconnects the session.

### 4. Audio
- **AAC** audio is decoded with FAAD2 and played as 48 kHz stereo through ALSA.
- Two output routes: `app_out_chromium` (default) or `app_out_media`, selectable in settings; the change takes effect after reconnect.
- 10–100 % navigation/media volume control in `CW Settings`.

### 5. Touch, gestures and native Tesla UX
- Multi-touch input from the car display is mapped back to the phone's virtual-display canvas and sent over the CarLink UIBC/touch channel.
- **Live edge-swipe gesture:** drag the left edge inward to go from split to fullscreen; drag the inner edge back to shrink to split. The window edge follows the finger 1:1.
- Native **top pull-down to dismiss**, matching the Tesla card gesture.
- Launcher entries `CarWith` and `CW Settings`; the app is placed through the QtCar plugin, not by replacing factory files.
- **Reverse gear and driver-assistance yielding:** the window yields to the rear camera / park assist / blind-spot camera / driver alerts, then restores; configurable delay (immediate or seconds) and restore toggle.
- **Steering-wheel media buttons:** the left-wheel previous / next / play-pause controls are routed to CarWith; phone-call, cruise and voice controls are left untouched. Connections are restored on deactivate/uninstall.
- **Follows Tesla day/night mode**, and can auto-open on a successful connection and remember the last split/fullscreen layout.

### 6. Settings that survive updates and reboots
`CW Settings` persists choices in `settings.conf`:

| Setting | Behaviour |
| --- | --- |
| CarWith Bluetooth / Wi-Fi hotspot | Toggle BLE advertising and the 5 GHz SoftAP |
| Hotspot password | Change the 5 GHz AP passphrase with the on-screen keypad |
| One-click repair / pair new phone / cancel pairing | Reset BLE + AP, clear the pairing cache on cancel |
| Display mode | Fullscreen-first (1920×1100) or split-first (1180×1020) canvas |
| Navigation / media volume | 10–100 % |
| Share car data with hotspot clients | Dedicated NAT chains; blocks the vehicle network range |
| Open CarWith on connect | Auto-open unless a safety state (e.g. reverse) is active |
| Remember last layout | Persist split vs fullscreen choice |
| Restore after reverse | Toggle automatic restore and set delay |
| Audio output channel | `app_out_chromium` / `app_out_media` |

### 7. Safe installation and rollback
- `carwith-rootd` is a small supervisor: it starts the view/link daemons from `/tmp`, tracks every started PID, bind mount, firewall chain and temporary file, restores the factory AppArmor profile, and trips a **two-failure circuit breaker** on QtCar instability.
- **Fail-closed compatibility checks:** the QtCar plugins validate the exact GNU Build IDs of QtCar / libQtCarGUI / libQtCarUIFramework and the view ABI size for the verified firmware; a mismatch refuses to load instead of guessing offsets.
- Runtime files live in `/tmp/carwith-0.1.0`; persistent settings/package live under `/opt/games/var/carwith`. The code does not write the read-only root filesystem or disable dm-verity.
- **Windows install & uninstall GUI** (`TeslaCarWith-Manager.exe`, built from `src/manager_win`):
  - embeds the car package and deploy/uninstall scripts;
  - uploads through your **existing authorized SSH access** (`ssh.exe` / `scp.exe -O` from Windows OpenSSH);
  - requires P-gear / stationary / screen-awake confirmation before writing;
  - verifies the package SHA-256 on the car before running it;
  - supports **check connection**, **install/update**, **stop only** (keep persisted files), and **full uninstall** (delete persisted files, restore factory state).

> The manager is a convenience wrapper around scripts that require root. Using it does not grant root. No instructions for obtaining root, enabling SSH, or setting up a persistent root entry are provided here.

### 8. Optional reversible vehicle enhancements (verified on 2026.2.11 Atom)

`CW Settings` now uses a Tesla-native 5-tab split-pane UI (Wireless & Hotspot, Display & Audio, Fullscreen & Sentry, Vehicle Tweaks, System & Maintenance) with day/night adaptation. All enhancement toggles are **off by default**, write **zero files to the read-only rootfs**, and are **100% reversible**:

| Feature / Toggle | What it does on the verified 2026.2.11 Atom baseline | How it is reversed |
| --- | --- | --- |
| **Atom Native Fullscreen UI (no reboot)** | In-memory toggle unlocking the native draggable fullscreen visualization panel (no 3D car model swapping, zero file writes, no `QtCar` restart); auto-collapses when shifting into Drive | Switch off to restore original bytes immediately |
| **Sentry Mode Remote Live Camera (CN unlock)** | P-gear interlocked; fail-closed MD5 check + reversible `/tmp` bind mounts for `QtCarServer` + `hermes-livestream` + in-memory `libQtCarGUI` patches (CN Android clients also require a compatible LSPosed bundle hook) | Switch off, stop, or uninstall to unmount and restore factory state |
| **Soft Reboot UI (`QtCar`)** | Double-tap P-gear interlocked soft restart of `QtCar` (~10 s); `carwith-rootd` automatically detects the new `QtCar` and re-injects all icons and features | N/A (preserves hotspot and persisted settings) |
| **Dynamic `phy#N` Hotspot Self-Healing** | Automatically recreates `cw0` (`TeslaCW-5G`) and rebinds DHCP `:67` within ~3 s after toggling Tesla's own Wi-Fi switch OFF/ON (`bcmdhd` reload) | Turn off hotspot toggle or uninstall |
| **Watch theater while driving** | Sets existing QtCar passenger-play values (`FEATURE_disablePassengerPlay=false`, `FEATURE_ignorePassengerPlaySeatSensor=true`, `GUI_arcadePassengerPlayAllowed=true`, `GUI_theaterIsLimitedToAudioOnly=false`, `GUI_browserIsLimitedToAudioOnly=false`) | Switch off: restores each captured original value |
| **Custom horn while driving** | Keeps `GUI_pesHornSoundEnabled` on so the chosen Boombox horn sound plays in gear without touching `GUI_disableHorn` | Switch off or uninstall: restores captured original |
| **Seat adjustment** | Sets `FEATURE_enableSeatAdjustment=true` to expose the on-screen seat-adjustment entry | Switch off: restores captured original |
| **Block OTA updates** | Suppresses the native update popup (`GUI_suppressSoftwareUpdatePopup`) and bind-mounts a private `/etc/hosts` copy blackholing `va.tesla.cn` | Switch off, stop, or uninstall: restores value and unmounts overlay |
| **One-click undo all enhancements** | Single button at the bottom of Vehicle Tweaks | Turns off all toggles (including Fullscreen UI and Sentry Live Camera) and restores factory values |

> [!WARNING]
> All items above are **opt-in experimental modifications** verified only on a **2021 Model 3, Intel Atom (MCU2), firmware 2026.2.11**. Other vehicles/firmware are unvalidated (self-test at your own risk). Viewing video or playing custom horn sounds while driving can distract the driver and may violate local laws; use seat adjustment, Sentry toggle, and soft reboot only while parked. **No root method is provided.**

---

## How it fits together

```text
 Xiaomi phone — stock CarWith (ICCOA CarLink)
        │
        ├── USB AOA (libusb, xHCI cooldown guard) ──────────────┐
        │                                                       │
        └── 5 GHz Wi-Fi ── cw0 SoftAP + DHCP                    │
             ▲ discovered via BSA BLE advertising (0xFCFB)      │
             │                                                  ▼
   ┌─────────────────────────────────────────────────────────────────────┐
   │  carwith-link  (ICCOA session, auth, RTP/MPEG-TS, UIBC/touch)      │
   │      ├─ H.264 → FFmpeg + Intel VAAPI iHD → X11 Pixmap              │
   │      ├─ AAC   → FAAD2 → ALSA (app_out_chromium / app_out_media)    │
   │      └─ settings.conf commands ◄─────────────┐                     │
   └───────────────────────────────────────────────┼─────────────────────┘
                                                   │
   carwith-rootd (supervisor / state / rollback)   │
   carwith-view   (X11 video compositor + CW Settings UI + touch/gesture)
       ▲                                           │
       │  X11 root properties / QtCarTouch         │
   QtCar plugins: libCarWithView.so, libCarWithSettings.so, carwith_sched4.so
       ├─ launcher entries + layout controller (split/full, reverse yield)
       └─ steering-wheel media buttons (left wheel prev/next/play-pause)

   Windows: TeslaCarWith-Manager.exe ── existing SSH ──► carwith-rootd + scripts
```

### Source map

| Path | Contents |
| --- | --- |
| [`src/common/`](src/common) | Firmware compatibility constants (Build IDs, ABI/offset checks), X11 IPC atoms, `carwith-ctl` helper |
| [`src/stage4/`](src/stage4) | Main receiver: CarLink/AOA link manager, VAAPI video, ALSA audio, X11 compositor + home/settings UI, platform glue, diagnostic probes |
| [`src/stage5/`](src/stage5) | 5 GHz SoftAP + DHCP/NAT helpers and BSA BLE advertising; Bluetooth/Wi-Fi smoke probes |
| [`src/plugin/`](src/plugin) | QtCar `LoadPlugin` entry, layout controller, native touch helpers, steering-wheel media-key bridge, settings app plugin |
| [`src/inject/`](src/inject) | `ptrace_call` helper and in-process QtTimer scheduling plugin |
| [`src/rootd/`](src/rootd) | `carwith-rootd` supervisor and rollback bookkeeping |
| [`src/manager_win/`](src/manager_win) | Standalone Windows installer/uninstaller GUI |
| [`scripts/`](scripts) | Deployment, idempotent uninstall, optional boot persistence, persistent-data removal |
| [`assets/`](assets) | App icons and Tesla launcher descriptors |
| [`docs/`](docs) | Build guides, previews, support images |
| [`build_stage4.py`](build_stage4.py) | Cross-compiles the car package with Zig, validates ELF/AVX/export symbols, builds tarball |
| [`build_manager_exe.py`](build_manager_exe.py) | Embeds the built package + scripts into the Windows GUI |

---

## Build from source

See the detailed bilingual guides: **[Build guide (English)](docs/BUILD.md)** · **[构建指南（简体中文）](docs/BUILD.zh-CN.md)**.

Short version (from a Windows checkout):

```powershell
py -3.13 -m pip install -r requirements-build.txt
# Clone the ICCOA dependency and provide your own authorized car headers/libs
# in deps/sdk, deps/qt4 and deps/syslibs (or use the documented path variables).
git clone https://github.com/luanqibazao0123-bot/touareg-iccoa.git third_party/touareg-iccoa
git -C third_party/touareg-iccoa checkout 5c1d5f93759938e4ccda8a80a41ca8118ae99966
git -C third_party/touareg-iccoa apply ../../docs/patches/iccoa_session_idr_gate.patch
$env:ZIG = "C:\path\to\zig.exe"    # Zig 0.14.1
py -3.13 .\build_stage4.py
py -3.13 .\build_manager_exe.py
```

Outputs (ignored by Git): `build/carwith-0.1.0/`, `build/carwith-stage4-0.1.0.tar.gz`, `dist/TeslaCarWith-Manager.exe`.

**What is not in this repository:** Zig, proprietary car firmware, Qt 4.8.7 or Tesla system libraries, extracted car headers/link stubs, pre-built binaries, dumps, logs, backups, SSH keys or user configuration. You must supply your own legally obtained firmware/headers. The build was re-run successfully on the cleaned source tree with Zig 0.14.1 (ELF x86-64, no YMM/ZMM AVX instructions, expected exports present) before publication.

---

## Compatibility & limitations

| Item | Verified reference |
| --- | --- |
| Vehicle | **2021 Tesla Model 3** |
| Infotainment computer | **Intel Atom (MCU2)** — Intel Atom A3950 @ 1.60 GHz, Intel HD Graphics 505 / `iHD` VAAPI driver |
| Firmware | **2026.2.11** (`TeslaMusic/feature-2026.2.11-605-882e7692ee`), Qt 4.8.7-based `QtCar` |
| OS userspace | Buildroot Linux, glibc 2.38 target, X11 |
| Phone | A Xiaomi phone with CarWith (ICCOA CarLink) support; **phone model and OS version are not part of this repository** |

- **Other vehicles, model years, trims, hardware revisions, firmware versions, phones or regions are unvalidated — self-test only.** In particular, MCU3 / AMD Ryzen cars have different binaries and offsets.
- The Build ID checks are **per firmware**. An OTA update will normally make the plugins refuse to load until offsets/Build IDs are re-verified. That is intentional.
- This is a **car-side receiver** that relies on the phone's existing CarWith stack. It does not ship Xiaomi software or a phone-side virtual machine, and it does not add CarPlay/Android Auto.
- Wireless performance depends on RF conditions, phone firmware and the car hotspot. The UI shows 30 fps in the preview; actual frame rate adapts to the connection.
- The project is not a polished retail product. Expect rough edges and review the source before deploying.
- The preview images are documentation renders. They are not evidence of a particular in-car test and should be replaced by your own photos when sharing results.

---

## Privacy, cleanliness and reporting issues

This public tree is a **new, clean source tree**, not a filtered copy of the private working directory.

- **Removed:** vehicle identifiers (VIN/serial/device IDs), personal phone model names, the original personal hotspot passphrase, SSH private/public keys and account credentials, raw vehicle and phone logs, firmware/ELF dumps, screenshots/backups, build outputs, local toolchains and extracted Tesla firmware, upstream reference checkouts, stage reports and personal paths.
- **Replaced:** the author-specific hotspot passphrase is now the public placeholder `246813579`; the default device label is the generic `Xiaomi Phone`; build scripts use paths relative to the repository instead of the author's machine.
- **Not included:** any root acquisition method.
- Generic protocol and infrastructure constants remain because the code needs them (e.g. the project's own `192.168.77.1` SoftAP address, `192.168.90.0/24` Tesla-network guard, ICCOA ports and UUIDs).

Before posting logs or screenshots in an issue, **redact VIN/device serials, phone names, IP/MAC addresses, SSIDs, keys and any personal information**. Runtime logs can contain USB serials, MAC addresses and device names. Do not upload raw `/mnt/persist_new/backup/` data or other factory partitions.

Use GitHub Issues for questions and bug reports; include the car model/year, infotainment CPU, firmware version, phone model/OS and a redacted description of what failed. No other contact channel or private support is offered.

---

## Credits & third-party software

CarWith to Tesla builds on open research and open-source work; see **[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)** for details.

- **[luanqibazao0123-bot/touareg-iccoa](https://github.com/luanqibazao0123-bot/touareg-iccoa)** — ICCOA CarLink protocol/session/AOA/crypto core compiled into the car link daemon (GPL-2.0). Its source is not bundled here; the build guide pins the tested commit.
- **[XiaoMiku01/allplay-tesla](https://github.com/XiaoMiku01/allplay-tesla)** — prior art for running a third-party projection client on Intel Atom QtCar, including native QtCar plugin, layout-controller, touch and steering-wheel interception patterns (GPL-3.0). This project follows the same native-plugin approach for CarWith.
- **[DooperJ/tesla-apviz-models](https://github.com/DooperJ/tesla-apviz-models)** — reference for unlocking the native Atom MCU2 fullscreen visualization UI (implemented here as a pure in-memory toggle without 3D model swapping).
- **[981773252/tesla-cn-live-camera-mod](https://github.com/981773252/tesla-cn-live-camera-mod)** — reference for CN Sentry Mode remote live camera car-side unlock and companion phone LSPosed hook.
- **FAAD2** (AAC decode, GPL-2.0) and **mbedTLS** (crypto, Apache-2.0 OR GPL-2.0-or-later), pulled in through the ICCOA dependency.
- **FFmpeg / libavcodec, libva, libusb, ALSA, X11, XRender, Cairo** — system libraries already present on, or linked for, the target.
- **Broadcom BSA** (`libbsa.so`) — Tesla's existing Bluetooth stack, used at runtime via its ABI; not redistributed.
- Build helpers: **Zig 0.14.1**, **Capstone**, **pyelftools**, **Pillow**.

Thank you to the authors and researchers who shared this ecosystem's prior work.

---

## License

The original code in this repository is released under the **GNU General Public License v3.0** — see [LICENSE](LICENSE). Third-party dependencies remain under their own licenses (see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)); no third-party firmware or binaries are included.

---

## Disclaimer

This is an independent hobbyist research project. It is **not affiliated with, sponsored by, or endorsed by Tesla, Inc., Xiaomi Corporation, the ICCOA/CarLink alliance, Broadcom, or any vehicle/phone manufacturer**. All trademarks belong to their respective owners.

Use only on vehicles and software you own or are legally authorized to modify, and only where such modification is lawful. Installing or running this code can affect the infotainment unit, vehicle functions, connectivity and warranty. You alone are responsible for compliance, safety and any damage. Always operate and test while parked; never interact with projection/debug interfaces while driving. The software is provided **“AS IS”, without warranty of any kind**.

---

## Support / 赞赏支持

If this open-source firmware helped your build, feel free to buy the maintainer a coffee! / 如果这个开源固件帮到了你，欢迎请作者喝杯咖啡：

<table align="center">
  <tr>
    <td align="center" width="300">
      <a href="https://buymeacoffee.com/victorhall6055" target="_blank">
        <img src="https://img.shields.io/badge/Buy%20Me%20A%20Coffee-Sponsor-FFDD00?style=for-the-badge&logo=buy-me-a-coffee&logoColor=black" alt="Buy Me A Coffee" width="240" />
      </a>
      <br/><br/>
      <a href="https://buymeacoffee.com/victorhall6055">BUY ME A COFFEE</a>
    </td>
    <td align="center" width="300">
      <img src="https://github.com/VictorHall6055/P4can-universal-noreboot-plus/blob/main/docs/images/sponsor.jpg?raw=true" alt="Sponsor QR Code / 赞赏码" width="220" />
    </td>
  </tr>
</table>
