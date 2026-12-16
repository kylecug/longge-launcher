#include "common.h"
#include "gui/GraphicsContext.h"
#include "gui/Alignment.h"
#include "gui/Render2D.h"
#include "themes/material/MaterialColorScheme.h"
#include "themes/IFontRepository.h"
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
    int slot = 0;
    for (int i = 0; i < (int)BrowserPage::Count; i++)
    {
        if (!_viewModel->IsPageAvailable((BrowserPage)i))
            continue;
        int width = 256 / count;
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
}
