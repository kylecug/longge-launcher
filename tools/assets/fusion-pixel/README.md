`cjk.nft2` is Fusion Pixel 12px 2026.11.10 (monospaced; SIL Open Font License 1.1, see
`licenses/fusion-pixel-OFL.txt`), the font of the Longge SC firmware: GB2312 from the zh_hans
version, the JIS X 0208 characters GB2312 lacks from the ja version. Made with

    python3 tools/make_cjk_font.py --full --source fusion-pixel-12px-monospaced-zh_hans.bdf \
        --japanese fusion-pixel-12px-monospaced-ja.bdf --output cjk.nft2

`arm9/data/FusionPixel-Latin-12.nft2`, the font built into the launcher, comes from the latin version:

    python3 tools/make_cjk_font.py --latin-only --source fusion-pixel-12px-monospaced-latin.bdf \
        --output FusionPixel-Latin-12.nft2

The CI copies `cjk.nft2` to `_pico/fonts`.
