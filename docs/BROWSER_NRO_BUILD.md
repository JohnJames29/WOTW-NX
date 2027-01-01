# Browser NRO generation

The installer builds the final NRO locally from a compiled ARM64 ELF, the
application's NACP metadata and its existing cover icon. This is the final
ELF-to-NRO build step, not full C/C++ source compilation.

`web/nro-builder.js` validates ELF64/AArch64 headers, segment permissions,
page-contiguous load layout, file/memory bounds and the GNU build ID. It copies
the three loadable segments, writes the NRO header and BSS size, and appends
the ASET cover/metadata section. The layout follows the ISC-licensed
[switch-tools elf2nro implementation](https://github.com/switchbrew/switch-tools/blob/master/src/elf2nro.c).

`nro-worker.js` runs this work off the UI thread. Transferable buffers avoid
another ELF-sized copy. The worker is terminated on completion, error or timeout.
The loader verifies every downloaded build component, then requires the completed
NRO's size and SHA-256 to match the approved native build before creating a ZIP.
There is no fallback to downloading a prebuilt NRO. A failed build stops packaging.

The signed-in account, a build server, game-file uploads, a compiler installation
and physical Switch access are unnecessary. Browser processing remains local.
Fresh installs and both update sources share the same build path; existing
save/settings preservation and installation migration remain unchanged.

Developers regenerate the compiled inputs with:

```
python tools/update_web_release.py --nro build/wotw_nx.nro --elf build/wotw_nx.elf
```

Pass `--devkitpro` for a non-default SDK directory. The helper strips debug data
without changing loadable code and verifies the inputs using native elf2nro.
The source archive omits the compiled ELF; rebuild it with BUILDING.md first.
The hosted/offline installer includes the ELF and never needs an input NRO.

No game code, rendering, input mapping, pairing or save format changes are needed.
All browser-generated runtime bytes must remain identical to the approved v1.0.0
NRO, including its title, publisher, version and icon.
