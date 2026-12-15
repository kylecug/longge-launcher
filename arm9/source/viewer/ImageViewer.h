#pragma once
#include "common.h"
#include "ViewerScreen.h"
#include "ViewerInput.h"

class ImageViewer
{
public:
    ImageViewer(ViewerScreen& top, ViewerScreen& bottom, ViewerInput& input)
        : _top(top), _bottom(bottom), _input(input) { }
    bool Open(const char* path) { return false; }
    bool Update() { return false; }
    void Apply() { }
    void Close() { }
private:
    ViewerScreen& _top;
    ViewerScreen& _bottom;
    ViewerInput& _input;
};
