# Haspe firmware

Haspe by Jaime Paiva · Våld Labs

An eight-stage MIDI sequencer for the M-VAVE SMC-Mixer. The sequencer runs on the mixer and sends notes, clock and transport over USB and Bluetooth MIDI.

For an installation on a mixer running M-VAVE V011, use the [Haspe download](https://valdlabs.com/haspe). Save your edits and verify the backup first. The installer accepts only the checked release. A compiler output file is not an installation image.

## Source layout

- `ctl/haspe.c` and its header implement timing, pitch, harmony, stage controls, factory patterns and LED feedback.
- `ctl/bank.c` and its header handle the eight user slots, record validation and panel snapshots.
- `platform.patch` connects the sequencer to the controller, USB descriptors, MIDI queues, Bluetooth, scanning, storage and host tests.
- `tests/haspe_test.c` exercises the controller and its emitted MIDI without a mixer.

## Prepare and run the host checks

From this directory, use a fresh checkout of [better-smc-mixer](https://github.com/doctorsolberg/better-smc-mixer/tree/c9e21cbdb583319c391f307d68e3739b76acad6a), Git, Make and a C compiler. The commands below use a temporary directory and leave the current checkout untouched.

```sh
set -eu
work=$(mktemp -d)
git clone --no-checkout --filter=blob:none https://github.com/doctorsolberg/better-smc-mixer.git "$work"
git -C "$work" checkout --detach c9e21cbdb583319c391f307d68e3739b76acad6a
git -C "$work" apply --check "$PWD/platform.patch"
git -C "$work" apply "$PWD/platform.patch"
cp ctl/haspe.c ctl/haspe.h ctl/bank.c ctl/bank.h "$work/firmware/ctl/"
cp tests/haspe_test.c "$work/firmware/tests/"
make -C "$work/firmware" haspe_check ../build/host/test_app_descriptors
"$work/build/host/test_app_descriptors"
```

## Build the application

In the same shell, use a Linux x86-64 environment with Docker and the prerequisites in the upstream build guide. The upstream dependency script fetches and checks the SDK and toolchain. Those dependencies have separate terms and are not bundled here.

```sh
cd "$work"
tools/env/fetch_deps.sh
BLE=1 tools/env/build_app.sh BLE_NAME=Haspe
test "$(wc -c < build/app-ble/app.bin)" -le 174976
```

The application is built in `build/app-ble/`. The size check alone does not establish that an image is safe to install. Do not write the application directly to flash. Keep backups and device data private.

## Terms

The [Haspe firmware licence](LICENSE) allows use, modification and sharing with visible credit. Sales are prohibited, including products incorporating this firmware. The [upstream MIT licence](LICENSE.better-smc-mixer) covers the better-smc-mixer portions of the patch. See the [upstream notices](https://github.com/doctorsolberg/better-smc-mixer/blob/c9e21cbdb583319c391f307d68e3739b76acad6a/NOTICE) for the third-party dependencies.

SMC-Mixer design © M-VAVE. All rights reserved. Våld Labs is independent of M-VAVE.
