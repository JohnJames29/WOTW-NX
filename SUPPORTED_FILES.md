# WOTW-NX v1.0.0 compatible game sources

Supply your own lawfully obtained original Xbox files, as an extracted folder or an uncompressed XDVDFS ISO/XISO. The image filename and extension do not determine compatibility. The Switch runs the extracted/prepared assets, not the image itself.

The port contains address-specific game hooks and native translations. The web installer validates the executable's actual loaded section layout and contents. It accepts the known original executable, recognized previous prepared layouts and the v1.0.0 output; unused header/certificate metadata differences are permitted when loaded sections remain equivalent. A genuinely different loaded-code/data revision requires engineering validation and is rejected as unsupported, not automatically called corrupt.

Required asset paths follow the original game's runtime lookups. XMF1 and XMF3 container lengths and section signatures are checked; arena objects receive the production graph/mip/reference validator and MEAT compatibility conversion when needed. Assets are not rejected solely for a noncanonical whole-file checksum. Two verified equivalent missing resource names can be supplied by exact same-content files already in the selected dump; originals are never renamed or modified.

Internally tested sources include the retained working prepared files and the owner's Xbox retail disc contents, including thirteen retail arena variants. All thirteen browser conversions match the native converter byte-for-byte. The owned real ISO extraction matches 454 native-extracted files. Synthetic partition-offset, cycle, traversal and truncation tests also pass.

This does not prove compatibility with every retail region, modification or independently obtained dump. Compressed CISO/CSO, encrypted console formats, other platforms and unverified executable code revisions are unsupported. Optional or changed asset content still needs normal gameplay acceptance testing; a valid container alone cannot establish its intended appearance.
