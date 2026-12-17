`cjk.nft2` is Fusion Pixel 12px (monospaced, zh_hans; SIL Open Font License 1.1, see
`licenses/fusion-pixel-OFL.txt`), the font of the Longge SC firmware, made with

    python3 tools/make_cjk_font.py --full --source fusion-pixel-12px-monospaced-zh_hans.bdf --output cjk.nft2

It is the launcher's CJK fallback font and the classic screen's font. The CI copies it to `_pico/fonts`.
