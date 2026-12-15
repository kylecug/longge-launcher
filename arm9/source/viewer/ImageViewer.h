#pragma once
#include "common.h"
#include "ViewerScreen.h"
#include "ViewerInput.h"
#include "Picture.h"

/// Picture viewer: the picture on the touch screen in 16 bit colour, with zoom, pan,
/// turning for portrait pictures and the other pictures of the folder on L and R; the
/// top screen shows a thumbnail with the visible part marked, and the file's details.
///
/// Everything needed to use it also shows on the touch screen (a short label with the
/// name, position and zoom), so it works without the top screen too.
class ImageViewer
{
public:
    ImageViewer(ViewerScreen& top, ViewerScreen& bottom, ViewerInput& input)
        : _input(input) { }
    ~ImageViewer();

    /// Shows the first picture; fades the screens in itself.
    bool Open(const char* path);
    /// Returns false to leave.
    bool Update();
    /// Writes the display registers; called right after vblank.
    void Apply();
    void Close();

private:
    enum class Rotation : u8 { None, Left, Right };
    enum class Anim : u8 { None, Zoom, Crossfade };

    void ListFolder(const char* path);
    void Load(int index, int direction);
    void FreePicture();
    void Prepare();
    void BuildLevels();
    void SetLevel(int level, int anchorX, int anchorY, bool animate);
    void Pan(int dx, int dy);

    int ViewW() const { return _rotation == Rotation::None ? 256 : 192; }
    int ViewH() const { return _rotation == Rotation::None ? 192 : 256; }

    struct Source
    {
        const u16* pixels;
        int w, h;
        int magnify;   // whole number >= 1
        int step;      // whole number >= 1
        int levelW, levelH;
    };
    Source GetSource() const;
    void Clamp();
    void RenderView(u16* dst);
    void RenderOverlay(u16* dst);
    void RenderMessage(u16* dst);
    void ShowLoading(bool firstOpen);
    void ShowProgress(int progress);
    static void ProgressThunk(int progress);
    void ShowOverlay(int frames);

    void RenderTopStatic();
    void RenderTopThumb();

    void SetLayer(int bg, int buffer, float magnify, float anchorX, float anchorY, int shiftX, Rotation rotation);

    ViewerInput& _input;

    // folder
    char _dir[256];
    char* _namePool = nullptr;
    u32* _nameOffsets = nullptr;
    u32* _sizes = nullptr;
    int _count = 0;
    int _index = 0;

    // picture
    Picture _pic;
    PictureError _error = PictureError::None;
    u16* _mips[4] = { };     // [k] = 1 / 2^k of the picture ([0] unused)
    int _mipW[4] = { }, _mipH[4] = { };
    u16* _fit = nullptr;     // the whole picture averaged down to screen size
    int _fitW = 0, _fitH = 0;
    float _fitScale = 1;
    float _levels[12];
    int _levelCount = 0;
    int _fitLevel = 0;
    int _level = 0;
    // view centre in picture pixels, 1/16 units
    int _cx = 0, _cy = 0;
    // velocity after a flick, in page pixels * 16 per frame
    int _vx = 0, _vy = 0;
    int _panHeld = 0;
    int _lastTapFrame = -100;
    Point _lastTap;
    bool _dragged = false;
    int _frame = 0;
    Rotation _rotation = Rotation::None;

    // bottom screen
    u16* _buffers[2];
    int _front = 0;
    bool _dirty = true;
    bool _swap = false;
    int _overlayTimer = 0;
    int _overlayAlpha = 0;

    // animation
    Anim _anim = Anim::None;
    int _animFrame = 0;
    int _animFrames = 0;
    float _zoomFrom = 1, _zoomTo = 1;
    float _anchorX = 128, _anchorY = 96;
    int _slideDir = 0;
    Rotation _oldRotation = Rotation::None;

    // top screen
    u16* _topCache = nullptr;
    u16* _thumb = nullptr;
    int _thumbX = 0, _thumbY = 0, _thumbW = 0, _thumbH = 0;
    bool _topDirty = true;
    bool _thumbDirty = false;
    int _progressShown = -1;
    bool _loadingFull = false;

    static ImageViewer* sCurrent;
};
