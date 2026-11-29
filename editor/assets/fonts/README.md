# Editor fonts

Vendored font files used by the editor UI (see docs/design/STYLE.md, section 3).

| File | Source | Version | License |
|---|---|---|---|
| Inter-Regular/Medium/SemiBold/Bold.ttf | https://github.com/rsms/inter | v4.1 (`Inter-4.1.zip`, sha256 `9883fdd4…6b11e`) | SIL OFL 1.1 (`Inter-OFL.txt`) |
| JetBrainsMono-Regular/Medium.ttf | https://github.com/JetBrains/JetBrainsMono | v2.304 (`JetBrainsMono-2.304.zip`, sha256 `6f6376c6…f7bbf`) | SIL OFL 1.1 (`JetBrainsMono-OFL.txt`) |
| SpaceGrotesk-Bold.ttf | https://github.com/floriankarsten/space-grotesk | 2.0.0 (`SpaceGrotesk-2.0.0.zip`, sha256 `53b41557…abffd`) | SIL OFL 1.1 (`SpaceGrotesk-OFL.txt`) |
| lucide.ttf | https://github.com/lucide-icons/lucide | 1.82.0 (`lucide-font-1.82.0.zip`, sha256 `2b9b3d15…cb7`) | ISC, parts MIT (`lucide-LICENSE.txt`) |

OFL fonts are allowed for font assets only (docs/DECISIONS.md). The files are embedded into the
editor binary at build time. To update one, replace the file, update this table and the codepoints in
`editor/app/Icons.h` (for Lucide).
