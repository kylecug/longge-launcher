#include "common.h"
#include "RomBrowserBannerListDisplayMode.h"

const RomBrowserBannerListDisplayMode RomBrowserBannerListDisplayMode::sInstance;
const RomBrowserBannerListDisplayMode RomBrowserBannerListDisplayMode::sCompactInstance(
    BannerListFileRecyclerAdapter::Kind::Compact);
const RomBrowserBannerListDisplayMode RomBrowserBannerListDisplayMode::sSmallIconInstance(
    BannerListFileRecyclerAdapter::Kind::SmallIcon);
