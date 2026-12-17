#include "common.h"
#include "gui/FocusManager.h"
#include "gui/views/ToastView.h"
#include "../viewModels/RomBrowserViewModel.h"
#include "RomBrowserBottomScreenView.h"

static void ShowClassicToast(const char* text)
{
    if (ClassicBrowserView::sToastSink)
        ClassicBrowserView::sToastSink->ShowToast(text);
}

RomBrowserBottomScreenView::RomBrowserBottomScreenView(
    RomBrowserBottomScreenViewModel* viewModel,
    const IThemeFileIconFactory* themeFileIconFactory,
    const IFontRepository* fontRepository)
    : _viewModel(viewModel)
    , _classic(ClassicBrowserView::CreateShared(viewModel->GetController(), themeFileIconFactory, fontRepository))
{
    _classic->SetParent(this);
    ToastView::sSink = ShowClassicToast;
}

void RomBrowserBottomScreenView::InitVram(const VramContext& vramContext)
{
    _classic->InitVram(vramContext);
}

void RomBrowserBottomScreenView::Update()
{
    _classic->Update();
}

void RomBrowserBottomScreenView::Draw(GraphicsContext& graphicsContext)
{
    _classic->Draw(graphicsContext);
}

void RomBrowserBottomScreenView::VBlank()
{
    _classic->VBlank();
}

void RomBrowserBottomScreenView::Focus(FocusManager& focusManager)
{
    focusManager.Focus(_classic);
}

SharedPtr<View> RomBrowserBottomScreenView::MoveFocus(const SharedPtr<View>& currentFocus,
    FocusMoveDirection direction, View* source)
{
    if (source == _classic.GetPointer())
        _classic->Move(direction);
    return nullptr;
}

bool RomBrowserBottomScreenView::HandleInput(const InputProvider& inputProvider, FocusManager& focusManager)
{
    return _classic->HandleInput(inputProvider, focusManager);
}

void RomBrowserBottomScreenView::HandlePenDown(const Point& touchPoint, FocusManager& focusManager)
{
    if (_viewModel->IsRomBrowserVisible())
        _classic->HandlePenDown(touchPoint, focusManager);
}

void RomBrowserBottomScreenView::RomBrowserViewModelInvalidated(const VramContext& vramContext)
{
    _classic->SetViewModel(_viewModel->GetRomBrowserViewModel());
}
