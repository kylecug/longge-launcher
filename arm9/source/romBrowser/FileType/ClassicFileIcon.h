#pragma once
#include "FileIcon.h"

enum { CLASSIC_ICON_FOLDER, CLASSIC_ICON_FILE, CLASSIC_ICON_NDS, CLASSIC_ICON_COUNT };

/// @brief The folder, file and DS card icons of the classic UI (see tools/gen_classic_icons.py): each has its own
///        palette, so it looks the same on every theme.
class ClassicFileIcon : public FileIcon
{
public:
    explicit ClassicFileIcon(u32 iconIndex)
        : _iconIndex(iconIndex) { }

    void UploadGraphics() override;
    void Draw(GraphicsContext& graphicsContext, const Rgb<8, 8, 8>& backgroundColor) override;
    bool GetAccentColor(Rgb<8, 8, 8>& accent) const override;

private:
    u32 _iconIndex;
};
