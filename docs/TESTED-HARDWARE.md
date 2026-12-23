# Where it was tested

Most results the project measured come from this one setup. Reports from other users are listed separately under [User reports](#user-reports). Anything else is untested.

## The hackintosh

| | |
| --- | --- |
| Laptop | HP Envy x360 13-bf (2022, convertible) |
| CPU | Intel Core i7-1250U (12th gen, Alder Lake-U, 2 P-cores + 8 E-cores, 12 threads) |
| Memory | 16 GB |
| Graphics | Intel Iris Xe (internal 2880 × 1800 OLED) |
| Wi-Fi | Intel AX211 (Wi-Fi 6E, CNVi, PCI device 8086:51F0), firmware `iwlwifi-so-a0-gf-a0-68` |
| Bluetooth | Intel AX211 Bluetooth on USB, 8087:0033 (Bluetooth 5.3), firmware loaded by IntelBluetoothFirmware |
| macOS | macOS Tahoe 26.7.1 (25G241). 26.7.2 (25G332), 26.7.3 (25G342), 26.7.4 (25G429) and 26.7.5 (25G450) verified offline, and reported working by users. Ventura 13.7.8 (22H730) from a USB hard disk, for 0.7.0-beta.4 and 0.8.0-alpha.1. Sequoia and Sonoma not tested on this machine |
| SMBIOS | MacBookPro16,2 |
| Bootloader | OpenCore 1.0.8 (release build) |

Kexts used with ForbiddenItlwm:

| Kext | Version |
| --- | --- |
| ForbiddenItlwm | 0.1.0-beta1 through 0.7.0-beta.4 and 0.8.0-alpha.1 in release and development builds, and 0.8.0-alpha.2 in development builds (Tahoe, listener on 149, including Continuity Camera `llw0` and `-itlawdlunassoc`; 0.7.0-beta.4 and 0.8.0-alpha.1 also on Ventura). The AirDrop scheduler (`itlawdlsched=1`) in research builds and from 0.7.0-alpha.1. Limits: one iPhone, so `-itlawdlmultipeer` was tested with one Apple device; 0.7.0-alpha.4's second channel only with a simulated second channel; no one-antenna card. The only non-Apple device tested is a Samsung Galaxy S25 Ultra (see below); other non-Apple AWDL peers are untested. The Sequoia and Sonoma builds are checked offline, not on this machine |
| BTLEAdvFixup | 0.8.0 through 0.9.14 in release and development builds (Tahoe; 0.9.13 and 0.9.14 also on Ventura), and 0.9.15 in development builds; `-btleadvnodupfilter` from 0.9.5, and `-btleadvlocalkeys -btleadvirklist` (Instant Hotspot) from 0.9.11. 0.9.8's code-signature fix hasn't been triggered here (it needs a long uptime) |
| Lilu | 1.7.2 |
| IntelBluetoothFirmware | 2.5.1 |
| BlueToolFixup | 2.7.3 |
| IntelBTPatcher | Disabled |

The laptop also loads kexts for its own hardware (graphics, audio, touchscreen, input, battery). They aren't part of ForbiddenItlwm. The laptop's complete OpenCore EFI, with ForbiddenItlwm in it, and its setup guide are published at [retropineaple/whateverxe-hp-envy-x360](https://github.com/retropineaple/whateverxe-hp-envy-x360).

## The iPhone

| | |
| --- | --- |
| Model | iPhone 11 |
| iOS | iOS 27.2 (24B119) |
| Wi-Fi and Bluetooth | Built in (Wi-Fi 6, Bluetooth 5.0) |
| AirDrop setting | Contacts Only on both devices for most tests, Everyone for 10 Minutes for some |

## Other devices

| | |
| --- | --- |
| Samsung Galaxy S25 Ultra (SM-S938B) | AirDrop both ways with 0.7.0-beta.2's code and with 0.8.0-alpha.2's, both in development builds (December 2026) |

## Conditions

- **The hackintosh's Wi-Fi:** connected to a normal 5 GHz network on channel 36 at 80 MHz for the coexistence results. AirDrop ran on channel 149 at 80 MHz beside it. For 0.8.0-alpha.2 the network was on 149 and on 153, both at 80 MHz.
- **The country:** the firmware learned it from nearby networks.
- **The iPhone's Wi-Fi:** tested in three states, which change the speed (see the README):
  - not associated
  - associated on channel 149
  - associated on channel 36
- **Transfers:** mostly 100 MB files, plus iPhone sysdiagnose files of up to about 500 MB, in both directions.
- **When:** November and December 2026.

## macOS builds

Which macOS builds AirDrop starts on, and what is known about each. Each macOS version has its own kexts.

| macOS | Build | Status |
| --- | --- | --- |
| Tahoe | 26.7.1 (25G241) | Tested on hardware |
| Tahoe | 26.7 (25G229) | The same IO80211Family, IOSkywalkFamily and kernel as 26.7.1. Wi-Fi side verified offline from Apple's Kernel Debug Kit, for 0.7.0-alpha.2. 26.7's installer bluetoothd is identical to 26.7.1's, so the patterns match |
| Tahoe | 26.7.3 (25G342) | Reported working by a user (AX210). Wi-Fi side verified offline from Apple's Kernel Debug Kit, BTLEAdvFixup's patterns from Apple's installer |
| Tahoe | 26.7.2 (25G332) | Reported working by a user (AX210). Wi-Fi side verified offline from Apple's Kernel Debug Kit. BTLEAdvFixup's patterns are the same bytes as 26.7.3's, except at the extendedConnection site, which has its own pattern |
| Tahoe | 26.7.2 (25G330) | Binary-identical to 25G332 in every kext the driver uses. Wi-Fi side verified offline from Apple's Kernel Debug Kit, for 0.7.0-alpha.2. No installer to check bluetoothd; very likely identical to 25G332's |
| Tahoe | 26.7.4 beta (25G422) | From 0.7.0-alpha.3, from a user's `check-my-mac.pl` report ([discussion #98](https://github.com/retropineaple/ForbiddenItlwm/discussions/98)), not from a Kernel Debug Kit: its IO80211Family code differs from 26.7.1's, but the six IO80211 tables, the AWDL layouts the driver checks and every import match, and BTLEAdvFixup's 26.7.3 patterns match its bluetoothd. Not tested on hardware |
| Tahoe | 26.7.3 (25G416) | From 0.7.0-beta.3, from a user's `check-my-mac.pl` report ([discussion #98](https://github.com/retropineaple/ForbiddenItlwm/discussions/98)), not from a Kernel Debug Kit: its kernel differs from 25G342's, but the six IO80211 tables, the AWDL layouts the driver checks, every import and BTLEAdvFixup's 26.7.3 AirDrop patterns match. The user reported AirDrop working both ways with `-itlawdlanybuild`. Instant Hotspot's patterns on this build aren't checked yet |
| Tahoe | 26.7.4 (25G424) | From 0.7.0-beta.4, from a user's `check-my-mac.pl` reports ([discussion #98](https://github.com/retropineaple/ForbiddenItlwm/discussions/98)), not from a Kernel Debug Kit: its kernel differs from 25G422's, but the six IO80211 tables, the AWDL layouts the driver checks, every import and BTLEAdvFixup's 26.7.3 AirDrop patterns match. The user reported AirDrop working both ways with `-itlawdlanybuild`. Instant Hotspot's patterns on this build aren't checked yet |
| Tahoe | 26.7.4 (25G429) | From 0.8.0-alpha.1 ([PR #176](https://github.com/retropineaple/ForbiddenItlwm/pull/176)), from `check-my-mac.pl` reports and hardware testing on AX200 and AX211 (including Meteor Lake AX211): six IO80211 tables, AWDL layouts and imports match; BTLEAdvFixup adds 26.7.4's own shifted `randomAddress` and `extendedConnection` patterns, and from 0.8.0-alpha.2 the Instant Hotspot patterns this build needs, checked against Apple's installer |
| Tahoe | 26.7.5 (25G450) | From 0.8.0-alpha.2. Checked offline from Apple's installer (its kernel collection and bluetoothd): it runs 26.7.4 25G429's kernel and has the same `bluetoothd`, so the same BTLEAdvFixup patterns match; the six IO80211 tables, the AWDL layouts the driver checks and every import match. A user reports AirDrop working both ways on it with 0.8.0-alpha.1 and `-itlawdlanybuild` (AX210, [#198](https://github.com/retropineaple/ForbiddenItlwm/issues/198)) |
| Tahoe | 26.7.5 beta (25G5511b) | From 0.8.0-alpha.2, from a user's `check-my-mac.pl` report ([discussion #98](https://github.com/retropineaple/ForbiddenItlwm/discussions/98)), not from a Kernel Debug Kit: its kernel is its own, but the six IO80211 tables, the AWDL layouts the driver checks, every import and BTLEAdvFixup's AirDrop patterns match. The user reported AirDrop working both ways with `-itlawdlanybuild`. Instant Hotspot's patterns on this build aren't checked yet |
| Sequoia | 15.7.3 (24G419), 15.7.4 (24G517), 15.7.8 (24G824), 15.7.9 (24G830) | The same six IO80211 tables and AirDrop, interface and buffer code as 15.8 (NAN code differs), IOSkywalkFamily's tables identical, all imports present. Wi-Fi side verified offline from Apple's Kernel Debug Kit, for 0.7.0-alpha.2. BTLEAdvFixup has patterns for 15.7.3 (from a user's codesign-verified files), 15.7.8 and 15.7.9 (from Apple's installers) from 0.7.0-alpha.2; 15.7.4's bluetoothd isn't checked. 15.7.8 was checked from its installer's kernel collection, not a KDK |
| Sequoia | 15.8 (24H23) | Verified offline from Apple's Kernel Debug Kit. AirDrop needs 0.5.1-test1 or later; not yet confirmed by a user on this build |
| Sequoia | 15.8.1 (24H32) | Runs 15.8's kernel, so AirDrop starts, but from 0.6.0-beta.1 the announcement copy stays off (not a verified build pair). Its Kernel Debug Kit is identical to 15.8's, so 0.7.0-alpha.2 puts it on the list. **AirDrop worked both ways with 0.5.1-test1 and 0.6.0-alpha.1**, reported by users (AX201, AX210; [#13](https://github.com/retropineaple/ForbiddenItlwm/issues/13), [#22](https://github.com/retropineaple/ForbiddenItlwm/issues/22)) |
| Sequoia | 15.8.2 (24H232, and 24H230) | Same kernel and IO80211Family as 15.8.3 (checked from both Kernel Debug Kits), so the build check passes, but from 0.6.0-beta.1 the announcement copy stays off (not a verified build pair); 0.7.0-alpha.2 puts both builds on the list. BTLEAdvFixup's patterns match. **AirDrop worked both ways with 0.5.1-test1 and 0.6.0-alpha.1**, reported by a user (AX201, [issue #7](https://github.com/retropineaple/ForbiddenItlwm/issues/7)). Earlier versions didn't send |
| Sequoia | 15.8.3 (24H241) | Wi-Fi side verified offline from Apple's Kernel Debug Kit, BTLEAdvFixup's patterns from Apple's installer. **AirDrop works both ways with 0.5.1-test1**, reported by a user (AX201, [#16](https://github.com/retropineaple/ForbiddenItlwm/issues/16)). Two users report Instant Hotspot working on it ([#39](https://github.com/retropineaple/ForbiddenItlwm/issues/39), [#153](https://github.com/retropineaple/ForbiddenItlwm/issues/153)) |
| Sequoia | 15.8.4 (24H326) | From 0.8.0-alpha.2. Checked offline from Apple's installer (its kernel collection and bluetoothd): the same six IO80211 tables and AWDL layouts as 15.8.3, every import present. Up to 0.8.0-alpha.1 AirDrop starts there as "expected", without the announcement copy, and BTLEAdvFixup lacks two of its AirDrop patterns ([#172](https://github.com/retropineaple/ForbiddenItlwm/issues/172)). 0.8.0-alpha.2 adds them, and Instant Hotspot's. A user reports AirDrop with an iPhone working with the same build entry and AirDrop patterns on 0.8.0-alpha.1 (AX201, [PR #199](https://github.com/retropineaple/ForbiddenItlwm/pull/199)) |
| Sequoia | 15.8.5 (24H350) | From 0.8.0-alpha.2. Runs 15.8.4's kernel and has the same `bluetoothd` (checked from Apple's installer), so the same patterns match. Not tested on hardware |
| Sonoma | 14.8.9 (23J631) | Test builds from 0.5.0-test1. Wi-Fi side verified offline from Apple's Kernel Debug Kit, BTLEAdvFixup's patterns from Apple's installer. First hardware report (0.5.4-beta.2, AX210, [#55](https://github.com/retropineaple/ForbiddenItlwm/issues/55)): the build check passes and the listener starts on 149, but macOS doesn't ask for `awdl0` (`ItlwmAWDLCreateRequests` 0). Fixed in 0.6.0-beta.3 ([PR #77](https://github.com/retropineaple/ForbiddenItlwm/pull/77)): one user reports AirDrop working both ways on an AX200 |
| Sonoma | 14.8.3 (23J220), 14.8.4 (23J319), 14.8.7 (23J520), 14.8.8 (23J620) | The same tables and AirDrop code as 14.8.9, IONetworkingFamily identical. Wi-Fi side verified offline from Apple's Kernel Debug Kit, for 0.7.0-alpha.2. From the installers: 14.8.8's bluetoothd matches the 14.8.9 set, and 14.8.7 gets two patterns of its own in 0.7.0-alpha.2; 14.8.3 and 14.8.4 aren't checked. 14.8.7 and 14.8.8 were checked from their installers' kernel collections (14.8.8 runs 14.8.9's kernel) |
| Sonoma | 14.8.10 (23J643) | From 0.8.0-alpha.2. Runs 14.8.9's kernel with an identical IO80211Family, and BTLEAdvFixup's 14.8.9 patterns match its bluetoothd (both checked from Apple's installer). Not tested on hardware |
| Sonoma | Other 14.4 to 14.8.x builds | The Sonoma kext runs as plain Wi-Fi; AirDrop stays off |
| Ventura | 13.7.8 (22H730) | From 0.7.0-beta.4 (AirDrop and Continuity Camera working from 0.8.0-alpha.1). Checked offline from Apple's installer (its kernel collection and bluetoothd): the IO80211 and IOSkywalk tables, the AWDL layouts the driver checks, every import of the Ventura kext, and a BTLEAdvFixup set of its own. Tested on the project's hackintosh from a USB hard disk: Wi-Fi, Bluetooth, AirDrop (both directions) and Continuity Camera work; Instant Hotspot lists the iPhone and joins briefly before dropping. Details in [VENTURA.md](VENTURA.md) |
| Any other build | | AirDrop stays off and normal Wi-Fi works |

The driver checks the build itself when it starts. On a build it doesn't know, it keeps AirDrop off instead of risking a kernel panic. BTLEAdvFixup's patterns are exact bytes from specific `bluetoothd` builds (26.7.1, 26.7.3, 26.7.2's own extendedConnection site and 26.7.4 25G429's own randomAddress and extendedConnection sites, shared by 26.7.5, on Tahoe, which also match 26.7, 25G416, 25G422 and 25G424; 15.8.3 and 15.7.x sets and two sites for 15.8.4 and 15.8.5 on Sequoia; 14.8.9 and 14.8.7 sites on Sonoma; one 13.7.8 set on Ventura). On other builds, `tools/compat/check_compat.sh` shows whether they still match, and the output of `tools/check-my-mac.pl`, posted in [discussion #98](https://github.com/retropineaple/ForbiddenItlwm/discussions/98), gives what's needed to add the build.

## User reports

Users on Reddit and GitHub have reported:

| Card | Reported on |
| --- | --- |
| Intel AX201 | macOS 26.7.1 |
| Intel AX211, on other machines than the test laptop | macOS 26.7.1 |
| Intel AX210 (desktop, Intel NUC8) | macOS 26.7.2, with 0.3.1-test1 (issue #8) |
| Intel AX210 | macOS 26.7.3, with 0.3.1-test1 (issue #5) |
| Intel AX201 | macOS Sequoia 15.8.2, with 0.3.0-beta1 and 0.4.1-beta1: Wi-Fi works; with 0.4.1 each device lists the other, but transfers don't work; with 0.5.0, `awdl0` is still never created; **with 0.5.1-test1, AirDrop works both ways** (issue #7) |
| Intel AX201 | macOS Sequoia 15.8, with 0.4.1-beta1: Wi-Fi works; the iPhone lists the Mac, but transfers don't work (issue #13, fixed in 0.5.1) |
| Intel AX201 (CNVi) | macOS Sequoia 15.8.3, with 0.3.0-beta1: Wi-Fi works, AirDrop transfers don't (fixed in 0.5.1). 0.4.x didn't start (issue #16, fixed in 0.5.0) |
| Intel AX210 (AMD Ryzen 7 5700X desktop) | macOS 26.7.3, with 0.5.0-test1: Wi-Fi and AirDrop work, listener on 149 at 80 MHz (issue #14) |
| Intel AX200 (AMD Ryzen 5 5600H laptop) | macOS Sequoia 15.6, with 0.4.1-beta1 plus local fixes, including the 0.5.1 pool-type fix: AirDrop works both ways on 149 at 80 MHz (issue #19) |
| Intel AX201 (Comet Lake-H, HP) | macOS Sequoia 15.8.3, with 0.5.1-test1: AirDrop works both ways (issue #16) |
| Intel AX201 (Comet Lake-H, MSI) | macOS Sequoia 15.8.1, with 0.5.1: AirDrop works both ways (issue #13) |
| Intel AX210 (AMD Ryzen 7 5800H laptop) | macOS Sequoia 15.8.1, with 0.5.1-test1: AirDrop works both ways; Mac → iPhone slower (issue #22). With 0.5.3-test1: AirDrop and Handoff work, AirPlay from it to a Mac mini works, Sidecar works over USB but not over Wi-Fi (issue #42) |
| Intel AX210 (Xiaomi Mi Notebook Pro) | macOS 26.7.2, with 0.5.0-test1: AirDrop works both ways, listener on 149 at 80 MHz in China (issue #18) |
| Intel AX201 (Tiger Lake-H, Dell G15) | macOS 26.7.3, with 0.5.0-test1: AirDrop works both ways; on channel 6 in Japan (issue #23) |
| Intel AX201 (Tiger Lake, dynabook G83) | macOS Sequoia 15.8.3, with 0.5.3-test1: AirDrop works both ways, also with an iPad, and iPad → Mac AirPlay works. On a network without 149, Mac → iPad works only without `-itlawdlcoexmulti` (issue #29) |
| Intel AX210 (Dell Precision 5540) | macOS 26.7.3, with 0.5.3-test1: Mac → iPhone works; iPhone → Mac stalls on large photos and videos. With 0.7.0-alpha.3 and the scheduler, on a router on 149: AirDrop works both ways, iPhone → Mac at 6 to 16 MB/s (issue #26) |
| Intel AX411 class (AX1690i) | macOS 26.7.2, with 0.4.1-beta1: AirDrop works both ways, on channel 6 (issue #15) |
| Intel AX211 (Lenovo ThinkPad E16 Gen 3, Raptor Lake, PCI 8086:51F1) | macOS 26.7.1, with 0.3.1-test1: AirDrop works both ways (issue #6, which found the frame padding fixed in that build) |
| Intel AX210 (Lenovo ThinkPad E14 Gen 5, AMD) | macOS 26.7.3, with 0.5.3-test1: the driver runs and the checks pass; AirDrop untested, no Apple device at hand (issue #43) |
| Intel AX210 | macOS 26.7.2, with 0.5.4-beta.2: AirDrop works both ways; Sidecar and Universal Control fail (issue #56, same cause as #42) |
| Intel AX200 (MacBookPro16,4 SMBIOS) | macOS 26.7.2, with BTLEAdvFixup 0.9.1: a new Bluetooth LE mouse pairs and stays connected (PR #31) |
| Intel AX210 (discrete, VT-d) | macOS 26.7.3: five nights of scheduled sleep with the full AirDrop flag set. Four woke normally, with Wi-Fi rejoining 6–10 s after the wake; on one the driver stayed unavailable until Wi-Fi was turned off and on (issue #38; the cause is fixed in 0.6.0-beta.4) |
| Intel AX200 | macOS 26.7.3, with a local build of 0.6.0-beta.1: AirDrop with a MacBook Air M1 works both ways, listener on 44 at 20 MHz, the hackintosh's Wi-Fi on 36 at 80 MHz ([PR #74](https://github.com/retropineaple/ForbiddenItlwm/pull/74)) |
| Intel AX211 | macOS 26.7.3, with the same-channel fix (PR #47): Mac → iPhone 27–33 MB/s instead of 3–4 MB/s (PR #47) |
| Intel AX210 (desktop, Intel NUC8i7HVK) | macOS 26.7.3, with the same-channel fix (PR #47): 19–26 MiB/s with the iPhone's network on 149 (issue #24) |
| Intel AX201 | macOS 26.7.3, with 0.6.0-alpha.1 in Japan: listener on channel 44 at 80 MHz, Mac → iPhone 26 MB/s, iPhone → Mac 27.6 MB/s (issues #17, #21) |
| Intel AX201 (Lenovo AIO, Tiger Lake) | macOS Sequoia 15.8.2, with 0.6.0-alpha.1 in China: iPhone → Mac about 40 MB/s, Mac → iPhone 27–31 MB/s, block ack agreed (issue #24). With 0.5.4-beta.2: Handoff works, but its badge shows an old device name; Instant Hotspot doesn't (issue #40) |
| Intel AX201 | macOS Sequoia 15.8.1, with 0.6.0-alpha.1, Mac's Wi-Fi and the listener both on 149: Mac → iPhone 28–30 MB/s, iPhone → Mac 36 MB/s, block ack agreed (issue #24) |
| Intel AX211 (Dell XPS) | macOS 26.7.3, with 0.6.0-alpha.1 in the UK, router on 44: iPhone → Mac works on 44 (it didn't on 0.5.4); Mac → iPhone stalls (issues #17, #63). With 0.6.0-beta.2, router on 44 at 80 MHz: Mac → iPhone 12.8 MB/s with block ack agreed (issue #63) |
| Intel AX201 (CNVi, Alder Lake or newer) | macOS 26.7.3: AirDrop with two iPads works both ways (iPad → Mac 24.5 MB/s on 0.6.0-beta.2); with an iPhone 17 Pro it fails, also on 0.6.0-beta.2. With 0.6.0-beta.3 the iPhone uses channel 44 and the iPad 149: with the iPads off, iPhone → Mac worked once, slowly, with the listener on 6; Mac → iPhone failed (issue #45, open) |
| Intel AX210 | Sonoma 14.8.9, with 0.5.4-beta.2: the listener starts, but `awdl0` isn't created (issue #55) |
| Intel AX200 | Sonoma 14.8.9, with the fix for #55 ([PR #77](https://github.com/retropineaple/ForbiddenItlwm/pull/77), in 0.6.0-beta.3): `awdl0` is created, AirDrop works both ways at 5–7 MB/s, listener on 149 at 20 MHz |
| Intel AX201 (MSI, Tiger Lake) | macOS 26.7.1, with 0.5.4-beta.2: transfers fail. With 0.6.0-beta.2 and the full tested set, router on 44 at 80 MHz: AirDrop works both ways, iPhone → Mac 16 MB/s, Mac → iPhone 12.9 MB/s (issue #53) |
| Intel AX210 (AMD Ryzen 9 7945HX) | macOS 26.7.2, with 0.5.4-beta.2: AirDrop finds nothing; the iPhone sends no data to the Mac. The cause was an empty SMBIOS serial; with a generated one, discovery and transfers work (issue #46, see TROUBLESHOOTING) |
| Intel AX211 (desktop) | macOS Sequoia: Wi-Fi and Bluetooth work, AirDrop and Handoff don't. No report since 0.6.0-beta.3 (issue #35, closed) |
| Intel AX210 (desktop, PCIe adapter) | macOS Sequoia 15.8.3, with 0.6.0-beta.2: AirDrop both ways and Universal Clipboard with a Mac and with an iPad. An iPhone 17 waits while the Mac is awake, because the Mac holds block ack. With 0.7.0-alpha.3 and `-itlawdlpeerhandoff`: AirDrop works both ways with the iPhone 17, the iPad and the Mac, alternating between them (issue #81) |
| Intel AX201 (Comet Lake) | macOS 26.7.3 build 25G416 (beta), with 0.6.0-beta.2 and `-itlawdlanybuild`: AirDrop works both ways, iPhone → Mac 9.7 MB/s. With `itlwm_he=1`, Wi-Fi dropped as soon as an AirDrop started (issue #83, fixed in 0.6.0-beta.4, confirmed by the reporter) |
| Intel Wireless-AC 9461 (CNVi, Ice Lake) | macOS 26.7.3, with 0.6.0-beta.2: Wi-Fi works, and the AirDrop listener runs on 149 and hears an Apple device. With 0.6.0-beta.3 on a 2.4 GHz network: one stream reported correctly, but the listener sat on channel 6 and two Macs weren't listed. With a later version the listener ran on 149 at 80 MHz, but the firmware kept restarting, which dropped Wi-Fi. 0.7.0-alpha.4 fixed that on an AX101 (#97); no report on this card since (issue #87, closed) |
| Intel AX210 (laptop, i7-7700HQ) | macOS 26.7.1: with 0.7.0-alpha.4 and a router at 160 MHz, the listener stayed on 6 or at 20 MHz while the firmware held a wrong country. With 0.7.0-beta.1: AirDrop works both ways with the listener at 80 MHz, iPhone → Mac about 15 MB/s, Mac → iPhone about 8 MB/s (issue #122) |
| Intel AX210 (Huawei MateBook 14, AMD) | macOS 26.7.3, with 0.7.0-beta.1: AirDrop works both ways after reordering kexts beside a NootedRed fork (the boot panic beside it is fixed in 0.7.0-beta.2); a first iPhone → Mac send sometimes needs a second try (issue #128) |
| Intel AX201 (CNVi, Alder Lake or newer) | macOS 26.7.3, with 0.7.0-beta.1: AirDrop works both ways with an iPad and an iPhone (iPad → Mac 23.4 MB/s, listener on 44 at 80 MHz); a first iPhone → Mac send sometimes fails and works on the second try (issue #45) |
| Intel AX101 (CNVi, `so-a0-hr-b0` firmware) | macOS 26.7.3, with 0.6.0-beta.4: the firmware restarts every few seconds with the AirDrop flags on, in both listener modes, so transfers don't finish. With 0.7.0-alpha.4: no restarts, AirDrop works both ways with a 581 MB file at 7 to 8 MB/s; a first iPhone → Mac send needed a second try (issue #97) |
| Intel Wireless-AC 7265 | macOS 26.7.3, with 0.6.0-beta.3: Wi-Fi works; no AirDrop, since the card runs on the part of the driver without AirDrop code and its Bluetooth 4.2 has no extended advertising (issue #95) |
| Intel AX211 (Meteor Lake CNVi, PCI `8086:7E40`, `ma-b0-gf-a0-83` firmware) | macOS 26.7.4 (25G429): Wi-Fi and AirDrop work on Intel's MLD firmware API ([PR #176](https://github.com/retropineaple/ForbiddenItlwm/pull/176), [PR #179](https://github.com/retropineaple/ForbiddenItlwm/pull/179), [PR #180](https://github.com/retropineaple/ForbiddenItlwm/pull/180)) |
| Intel AX210 | macOS 26.7.3, with `-itlawdlunassoc`: unassociated AirDrop works without joining a Wi-Fi network ([PR #186](https://github.com/retropineaple/ForbiddenItlwm/pull/186)) |
| Intel AX201 (Intel NUC X15 LAPKC71F, i7-11800H, PCI `8086:43F0`) | macOS Sequoia 15.8.4 (24H326), with 0.8.0-alpha.1 plus this build's entry and its two BTLEAdvFixup patterns, and `-btleadv`: AirDrop with an iPhone works ([PR #199](https://github.com/retropineaple/ForbiddenItlwm/pull/199)) |
| Intel AX210 (iMac20,1 SMBIOS) | macOS 26.7.5 (25G450), with 0.8.0-alpha.1 and `-btleadv -itlawdlanybuild itlwm_he=1`: Wi-Fi 6 at 80 MHz, and AirDrop (Quick Share) works both ways with a Galaxy S24+ (37 MB in 5 s to the Mac, 3 s from it) ([#198](https://github.com/retropineaple/ForbiddenItlwm/issues/198)) |
| Intel AX201 | macOS 26.7.3 (25G342): Continuity Camera works, video and live audio ([#155](https://github.com/retropineaple/ForbiddenItlwm/issues/155)) |
| Intel AX211 (Lenovo ThinkPad L13 Yoga Gen 4) | Tahoe, with 0.8.0-alpha.1: Continuity Camera works, a bit laggy ([#155](https://github.com/retropineaple/ForbiddenItlwm/issues/155)). On 26.7.3, unlocking with an Apple Watch works with the code that `-itlawdlfakeranging` is based on ([#85](https://github.com/retropineaple/ForbiddenItlwm/issues/85)) |
| Intel Wireless-AC 8260 (`8086:24f3`, older driver part) | macOS 26.7.4 (25G429), with the opt-in older-card AirDrop, router on 48 at 80 MHz: AirDrop works both ways with an AC 9461 hackintosh, an M2 Mac and an iPhone 13 Pro. One 180 MB send stalled, and iPhones found the Mac only sometimes ([PR #183](https://github.com/retropineaple/ForbiddenItlwm/pull/183)) |
| Intel Wireless-AC 9461 (`8086:9df0`, older driver part) | macOS 26.7.4 (25G429), the same: AirDrop works both ways with the AC 8260 and a MacBook Air M2, and an iPhone X sent it files of up to 180 MB, sometimes on the second try ([PR #183](https://github.com/retropineaple/ForbiddenItlwm/pull/183)) |
| Intel Wireless-AC 9560 (`8086:a370`, older driver part) | macOS 26.7.4, with the opt-in older-card AirDrop, router on 149: 158 MB from the Mac to an iPad at 1.24 MB/s. On 26.7.3 with `-itlawdliwmrate54 -itlawdliwmht` 1.88 MB/s, with `-itlawdliwm2x2` too 2.48 MB/s. A run that also had `-itlawdliwmba`, which can stop Wi-Fi until a reboot: iPad → Mac 3.92 MB/s, Mac → iPad 2.56 MB/s ([PR #183](https://github.com/retropineaple/ForbiddenItlwm/pull/183), [PR #184](https://github.com/retropineaple/ForbiddenItlwm/pull/184)) |
| Intel Wireless-AC 9560 (Intel NUC8i5BEK, `8086:9df0`, older driver part) | macOS Sequoia 15.8.3, with an early test build of the older-card AirDrop, on channel 149: works both ways with an iPhone 12, very slowly ([#37](https://github.com/retropineaple/ForbiddenItlwm/issues/37)) |

The project hasn't verified these reports. The platforms, and which features were tried, vary between them.

## Not tested

- Other Intel cards, and other laptops with an AX211, beyond the user reports above
- Other macOS builds, and anything newer than 26.7.1 on the project's own hackintosh
- **macOS Sequoia on the project's own hackintosh.** The Sequoia build was verified offline from the 15.8 and 15.8.3 Kernel Debug Kits, and in the user reports so far (above) Wi-Fi works. With 0.5.1-test1 users report AirDrop working both ways on 15.8.1 (#13, #22), 15.8.2 (#7), 15.8.3 (#16) and 15.6 (#19), and with 0.6.0-alpha.1 on 15.8.1 and 15.8.2 at up to 40 MB/s (#24). On 15.8.4 a user reports it working with alpha.2's build entry and patterns (PR #199)
- **macOS Sonoma (test build).** Verified offline from the 14.8.9 Kernel Debug Kit. One user booted it (#55): Wi-Fi and the listener start, but `awdl0` wasn't created; with the fix in 0.6.0-beta.3, another user reports AirDrop working (PR #77)
- Non-Apple AWDL peers other than the S25 Ultra above (a user reports a Galaxy S24+ working, #198), such as Windows apps with their own AWDL ([#136](https://github.com/retropineaple/ForbiddenItlwm/issues/136))
- Sidecar and Universal Control, with an iPad or a second Mac
- The AirDrop on older cards (8000 and 9000 series): only users have tested it
- iPads, other iPhones, other Macs (users report iPads working, #29 and #45, and AirPlay to a Mac mini, #42; AirDrop with a Mac as the other device is reported working by three users: on the stock 0.6.0-beta.2 (#81), on a local build of 0.6.0-beta.1 (PR #74) and on a modified build (PR #44), #33)
- Sleep and wake (one user report: four of five nights fine, #38), sleep during a transfer, and long-term stability
