# Haspe

Haspe by Jaime Paiva · Våld Labs

An eight-stage MIDI sequencer for the M-VAVE SMC-Mixer and the browser. Each fader sets a pitch. Turn the dial above it to decide how many pulses that stage lasts. A longer stage shifts the rhythm of everything that follows.

[Play Haspe and read the controls](https://valdlabs.com/haspe) · [Printable guide](https://valdlabs.com/haspe/Haspe-controls.pdf)

## Play locally

Open `index.html` in a browser and press Play. The internal monitor works without a mixer. Try holding S while turning a dial to change the division of a single stage. Use SHIFT + M to skip a stage live and press the same pair again to bring it back.

For MIDI, serve this folder with a local web server or over HTTPS and use a browser with Web MIDI support. Choose MIDI, enable access and select an output. The Library saves patterns in browser storage. Export a pattern or MIDI file to keep an independent copy.

## Source

The [firmware source, tests and build instructions](firmware/) cover the SMC-Mixer. The browser companion runs directly from the HTML, CSS and JavaScript in this repository without a build step. The engine schedules stages, the player handles sound and MIDI, and the file codec preserves existing pattern formats. The separate download on the product page includes the V011 installer.

## Credits and terms

The [firmware licence](firmware/LICENSE) allows use, modification and sharing with visible credit. You may not sell the firmware or products built with it.

The original companion code and interface are source-available under the [Haspe licence](LICENSE). Keep the licence and visible credit when sharing or modifying the companion. Selling the code or products built with it requires prior written permission. You can release and sell your own music without attribution.

SMC-Mixer design © M-VAVE. All rights reserved. Våld Labs is independent of M-VAVE. The [Plus Jakarta Sans](assets/jakarta-license.txt) and [Space Mono](assets/mono-license.txt) fonts retain their own licences.
