#pragma once
#include "IconAccent.h"
#include "FileIcon.h"
#include "BmpFileIconData.h"
#include "core/SharedPtr.h"

/// @brief Icon of a file loaded from an external 32x32 4 bpp 16-color BMP file.
class BmpFileIcon : public FileIcon
{
public:
    explicit BmpFileIcon(SharedPtr<BmpFileIconData> iconData)
        : _iconData(std::move(iconData)) { }

    void UploadGraphics() override;

    void Draw(GraphicsContext& graphicsContext, const Rgb<8, 8, 8>& backgroundColor) override;

    bool GetAccentColor(Rgb<8, 8, 8>& accent) const override
    {
        return _iconData && _iconData->IsLoaded() && IconAccent::FromIcon4bpp(_iconData->GetGfx(), _iconData->GetPltt(), accent);
    }

private:
    SharedPtr<BmpFileIconData> _iconData;
};
