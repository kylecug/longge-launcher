#include "common.h"
#include "FusionPixel-Latin-12_nft2.h"
#include "DefaultFontRepository.h"

// Fusion Pixel 12px for every text: the whole font from /_pico/fonts/cjk.nft2 (Chinese, Japanese,
// Latin) when it is there, else the Latin part built into the launcher.
const nft2_header_t* DefaultFontRepository::GetFont(FontType fontType) const
{
    const nft2_header_t* full = nft2_getFallbackFont();
    return full ? full : (const nft2_header_t*)FusionPixel_Latin_12_nft2;
}
