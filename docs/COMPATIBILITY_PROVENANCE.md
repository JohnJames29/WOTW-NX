# Conversion provenance

The existing working asset set contains the PC port's MEAT object injection.
The original Xbox disc assets do not. The r21 installer uses an in-memory
adaptation of the PC port's object injector to recreate the already working
assets using only data read from the user's own files.

Upstream: shihabal3amri/tom-jerry-war-of-the-whiskers-pc

- Pinned commit: d6d980119df444700a7bbf66d548646a7f5ddcb4
- Injector: https://github.com/shihabal3amri/tom-jerry-war-of-the-whiskers-pc/blob/d6d980119df444700a7bbf66d548646a7f5ddcb4/port/src/setup/xmf_inject.cpp
- Format derivation and Python reference: https://github.com/shihabal3amri/tom-jerry-war-of-the-whiskers-pc/blob/d6d980119df444700a7bbf66d548646a7f5ddcb4/port/tools/xmf_inject.py
- Arena/donor mapping: https://github.com/shihabal3amri/tom-jerry-war-of-the-whiskers-pc/blob/d6d980119df444700a7bbf66d548646a7f5ddcb4/port/tools/inject_meat.py

The adaptation is in tools/windows_setup/xmf_compat.cpp. It removes upstream
file operations, adds checked reads and overflow-safe section accounting,
checks texture mip and palette extents, and exposes in-memory conversion.
Only verified input digests can reach the conversion path. Conversion output
must match the original working manifest's size AND complete SHA-256.

The donor is GFX/KITCHEN/OBJECTS.xmf, object WPH2. Both the verified disc and
the previously supported prepared donor produce identical conversion results.
No donor bytes, retail objects, retail textures, executable patches containing
retail code, or game files are distributed.

This attribution does not resolve the broader source/dependency licensing
status described in LICENSE_STATUS.md.
