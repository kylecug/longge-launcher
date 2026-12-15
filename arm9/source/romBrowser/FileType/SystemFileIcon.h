#pragma once
#include "FileIcon.h"

/// @brief One of the built-in icons (see systemIcons.h) for roms that open in an
///        emulator, text files and pictures.
class SystemFileIcon : public FileIcon
{
public:
    explicit SystemFileIcon(u32 iconIndex)
        : _iconIndex(iconIndex) { }

    /// @brief Finds the built-in icon for a file extension.
    /// @return The icon index, or -1 when there is none.
    static int FindIconForExtension(const char* extension);

    /// @brief Finds the built-in icon for a file name or path, by its extension.
    static int FindIconForFileName(const char* fileName);

    void UploadGraphics() override;
    void Draw(GraphicsContext& graphicsContext, const Rgb<8, 8, 8>& backgroundColor) override;
    bool GetAccentColor(Rgb<8, 8, 8>& accent) const override;

private:
    u32 _iconIndex;
};
