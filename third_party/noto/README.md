# Settings fonts

The settings panel embeds regular and bold subsets of
[Noto Sans CJK SC 2.004](https://github.com/notofonts/noto-cjk/releases/tag/Sans2.004)
under the [SIL Open Font License 1.1](LICENSE.txt). The glyphs cover the
menu, language names and basic device labels. Rebuild the subsets after
adding new characters to the panel. Normal and offline builds use the
checked-in data and require no font tools.

The inputs are face 2 of the following collections from Ubuntu's
`fonts-noto-cjk` package, version `1:20240730+repack1-1build1`.

| Collection | SHA-256 |
| --- | --- |
| NotoSansCJK-Regular.ttc | `b76b0433203017ca80401b2ee0dd69350349871c4b19d504c34dbdd80541690a` |
| NotoSansCJK-Bold.ttc | `faa5f3656a78b2e2d450d27fe8382c778bc2b6bb5ea29c986664a6a435056ceb` |

Use fontTools 4.69.1 and the encoder from the [Dear ImGui 1.92.8
archive](../imgui/UPSTREAM.json). From the repository root run

```sh
c++ -O2 "$IMGUI_SOURCE/misc/fonts/binary_to_compressed_c.cpp" -o "$WORK/binary_to_compressed_c"
python3 -B tools/subset_settings_fonts.py /usr/share/fonts/opentype/noto "$WORK/binary_to_compressed_c"
```

The launcher uses a separate subset of the same two fonts. Its entries
come from the message catalog and game language names. Pass
`--launcher` to the same command to regenerate `launcher_fonts.inl`.
User-defined paths and names can also use an installed fallback font.
