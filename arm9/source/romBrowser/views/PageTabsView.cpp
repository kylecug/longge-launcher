#include "common.h"
#include "gui/GraphicsContext.h"
#include "gui/Alignment.h"
#include "gui/Render2D.h"
#include "themes/material/MaterialColorScheme.h"
#include "themes/IFontRepository.h"
#include "core/mini-printf.h"
#include "../viewModels/RomBrowserAppBarViewModel.h"
#include "PageTabsView.h"

static const char* const kPageNames[(int)BrowserPage::Count] =
    { "Favorites", "NDS SD", "GBA SD", "GBA NOR" };

PageTabsView::PageTabsView(RomBrowserAppBarViewModel* viewModel,
    const MaterialColorScheme* materialColorScheme, const IFontRepository* fontRepository)
    : _viewModel(viewModel), _materialColorScheme(materialColorScheme)
{
    for (int i = 0; i < (int)BrowserPage::Count; i++)
    {
        _labels[i] = Label2DView::CreateShared(64, HEIGHT, 16, fontRepository->GetFont(FontType::Medium7_5));
        _labels[i]->SetHorizontalAlignment(Alignment::Center);
        _labels[i]->SetText(kPageNames[i]);
        AddChildTail(_labels[i].GetPointer());
    }
    _markLabel = Label2DView::CreateShared(48, HEIGHT, 12, fontRepository->GetFont(FontType::Medium7_5));
    _markLabel->SetHorizontalAlignment(Alignment::End);
    _markLabel->SetText("");
    AddChildTail(_markLabel.GetPointer());
}

void PageTabsView::Update()
{
    // the pages there are share the width evenly
    int count = 0;
    for (int i = 0; i < (int)BrowserPage::Count; i++)
    {
        if (_viewModel->IsPageAvailable((BrowserPage)i))
            count++;
    }
    // while marking, the right end shows the count and the tabs share what is left
    const bool marking = _viewModel->IsMultiSelect() || _viewModel->GetMarkedCount() != 0;
    const int span = marking ? 208 : 256;
    int marked = marking ? (int)_viewModel->GetMarkedCount() : -1;
    if (marked != _markedShown)
    {
        _markedShown = marked;
        if (marking)
            mini_snprintf(_markText, sizeof(_markText), "%d marked", marked);
        else
            _markText[0] = 0;
        _markLabel->SetText(_markText);
    }
    _markLabel->SetPosition(256 - 4 - 48, _position.y);
    int slot = 0;
    for (int i = 0; i < (int)BrowserPage::Count; i++)
    {
        if (!_viewModel->IsPageAvailable((BrowserPage)i))
            continue;
        int width = span / count;
        _labels[i]->SetPosition(slot * width + (width - 64) / 2, _position.y);
        slot++;
    }
    ViewContainer::Update();
}

void PageTabsView::Draw(GraphicsContext& graphicsContext)
{
    const auto& scheme = *_materialColorScheme;
    const auto ground = Render2D::GroundAt(HEIGHT / 2, scheme.inverseOnSurface);
    const BrowserPage current = _viewModel->GetPage();
    for (int i = 0; i < (int)BrowserPage::Count; i++)
    {
        if (!_viewModel->IsPageAvailable((BrowserPage)i))
            continue;
        _labels[i]->SetBackgroundColor(ground);
        _labels[i]->SetForegroundColor((BrowserPage)i == current ? scheme.primary : scheme.onSurfaceVariant);
        _labels[i]->Draw(graphicsContext);
    }
    if (_markedShown >= 0)
    {
        _markLabel->SetBackgroundColor(ground);
        _markLabel->SetForegroundColor(scheme.primary);
        _markLabel->Draw(graphicsContext);
    }
}
