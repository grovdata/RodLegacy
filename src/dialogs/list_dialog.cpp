#include "dialogs/list_dialog.h"
#include "dialogs/dos_ui.h"
#include "core/state.h"
#include "gfx/SFont.h"
#include "ui/main_font.h"
#include "ui/button.h"

ListDialog::ListDialog(DialogConfig config, ListDialogConfig listConfig)
    : Dialog(config),         
      listConfig(listConfig)
{
    // Rows are written into mainBitmap, so it must be blitted even without config content.
    mainBitmapHasContent = true;
    rowHeight = listConfig.rowHeight > 0 ? listConfig.rowHeight
                                        : SFont_TextHeight(config.font);
    if (rowHeight > 0 && listConfig.listBoxRect.h > 0) {
        visibleItems = SDL_max(1, listConfig.listBoxRect.h / rowHeight);
    }

    ButtonConfig topConfig;
    topConfig.text = std::string(1, MAIN_FONT_SCROLL_TOP);
    topConfig.bounds = listConfig.scrollButtons.topRect;
    topConfig.fillColor = config.backgroundColor;
    topConfig.borderColor = config.borderColor;
    topConfig.textColor = ButtonDefaultChoiceColor;
    topConfig.onClick = [this]() {
        scrollOffset = 0;
    };
    scrollTopBtn = new Button(topConfig);

    ButtonConfig upConfig;
    upConfig.text = std::string(1, MAIN_FONT_SCROLL_UP);
    upConfig.bounds = listConfig.scrollButtons.upRect;
    upConfig.fillColor = config.backgroundColor;
    upConfig.borderColor = config.borderColor;
    upConfig.textColor = ButtonDefaultChoiceColor;
    upConfig.onClick = [this]() {
        if (scrollOffset > 0) scrollOffset--;
    };
    scrollUpBtn = new Button(upConfig);
    
    ButtonConfig downConfig;
    downConfig.text = std::string(1, MAIN_FONT_SCROLL_DOWN);
    downConfig.bounds = listConfig.scrollButtons.downRect;
    downConfig.fillColor = config.backgroundColor;
    downConfig.borderColor = config.borderColor;
    downConfig.textColor = ButtonDefaultChoiceColor;
    downConfig.onClick = [this]() {
        if (scrollOffset + visibleItems < static_cast<int>(this->listConfig.labels.size())) 
            scrollOffset++;
    };
    scrollDownBtn = new Button(downConfig);

    ButtonConfig bottomConfig;
    bottomConfig.text = std::string(1, MAIN_FONT_SCROLL_BOTTOM);
    bottomConfig.bounds = listConfig.scrollButtons.bottomRect;
    bottomConfig.fillColor = config.backgroundColor;
    bottomConfig.borderColor = config.borderColor;
    bottomConfig.textColor = ButtonDefaultChoiceColor;
    bottomConfig.onClick = [this]() {
        scrollOffset = static_cast<int>(this->listConfig.labels.size()) - visibleItems;
        if (scrollOffset < 0) scrollOffset = 0;
    };
    scrollBottomBtn = new Button(bottomConfig);
    
    buttons.push_back(scrollTopBtn);
    buttons.push_back(scrollUpBtn);
    buttons.push_back(scrollDownBtn);
    buttons.push_back(scrollBottomBtn);
    PopulateList();
}

ListDialog::~ListDialog() {
    
}

void ListDialog::Draw() {
    Dialog::Draw();

    if (!IsVisible()) return;

    SDL_Rect clearRect = listConfig.listBoxRect;
    SDL_FillRect(mainBitmap->GetSurface(), &clearRect, 0);

    const int lastVisible =
        SDL_min(scrollOffset + visibleItems, (int)listConfig.labels.size());

    for (int i = scrollOffset; i < lastVisible; i++) {
        const int rowY = listConfig.listBoxRect.y + (i - scrollOffset) * rowHeight;

        SFont_Write(mainBitmap->GetSurface(), config.font,
                    listConfig.listBoxRect.x, rowY, listConfig.labels[i].c_str());

    }

    // Optional: callers without room leave selectedItemRect empty.
    const bool hasReadout = listConfig.selectedItemRect.w > 0 &&
                            listConfig.selectedItemRect.h > 0;
    if (selectedIndex != -1 && hasReadout) {
        SDL_Rect readoutRect = listConfig.selectedItemRect;
        SDL_FillRect(mainBitmap->GetSurface(), &readoutRect, 0);

        int textWidth = SFont_TextWidth(config.font, listConfig.labels[selectedIndex].c_str());
        int xOffset = (listConfig.selectedItemRect.w - textWidth) / 2;
        SFont_Write(mainBitmap->GetSurface(), config.font,
                    listConfig.selectedItemRect.x + xOffset,
                    listConfig.selectedItemRect.y,
                    listConfig.labels[selectedIndex].c_str());
    }

    // After every write: UpdateFromSurface recreates the texture and drops the colour mod.
    mainBitmap->UpdateFromSurface();
    // A list over artwork of its own (no panel) keeps its colour; DOS's book rows are black on white too.
    const bool panel = !config.contentAreas.empty();
    if (listConfig.textColor.a > 0 || (SrLibDos() && panel)) {
        const SDL_Color own = listConfig.textColor.a > 0 ? listConfig.textColor : SDL_Color{255, 255, 255, 255};
        const SDL_Color c = panel ? dosui::PanelText(DosScheme(), own) : own;
        SDL_SetTextureColorMod(mainBitmap->GetTexture(), c.r, c.g, c.b);
    }

    // Swatches go straight to the renderer too, or the DOS text colour mod blackens them.
    for (int i = scrollOffset; i < lastVisible && i < static_cast<int>(listConfig.swatches.size()); i++) {
        SDL_Surface* swatch = listConfig.swatches[i];
        if (!swatch) continue;
        SDL_Texture* tex = SDL_CreateTextureFromSurface(renderer, swatch);
        if (!tex) continue;
        const SDL_Rect dstRect = {listConfig.listBoxRect.x + listConfig.listBoxRect.w - swatch->w - 2,
                                  listConfig.listBoxRect.y + (i - scrollOffset) * rowHeight, swatch->w, swatch->h};
        SDL_RenderCopy(renderer, tex, nullptr, &dstRect);
        SDL_DestroyTexture(tex);
    }

    // Straight to the renderer so the list's colour mod does not tint it.
    if (listConfig.selectionBoxColor.a > 0 &&
        selectedIndex >= scrollOffset && selectedIndex < lastVisible) {
        SDL_Rect boxRect = {listConfig.listBoxRect.x - 1,
                        listConfig.listBoxRect.y + (selectedIndex - scrollOffset) * rowHeight - 1,
                        listConfig.listBoxRect.w + 2,
                        rowHeight + 1};
        Uint8 r, g, b, a;
        SDL_GetRenderDrawColor(renderer, &r, &g, &b, &a);
        const SDL_Color box = dosui::Frame(DosScheme(), listConfig.selectionBoxColor);
        SDL_SetRenderDrawColor(renderer, box.r, box.g, box.b, box.a);
        SDL_RenderDrawRect(renderer, &boxRect);
        SDL_SetRenderDrawColor(renderer, r, g, b, a);
    }
}

void ListDialog::PopulateList() {

}

void ListDialog::SetSwatch(int index, SDL_Surface* swatch) {
    if (index < 0 || index >= static_cast<int>(listConfig.swatches.size())) return;
    listConfig.swatches[index] = swatch;
}

void ListDialog::SetLabels(const std::vector<std::string>& labels, const std::vector<SDL_Surface*>& swatches) {
    listConfig.labels = labels;
    listConfig.swatches = swatches;
    selectedIndex = -1;
    scrollOffset = 0;
}

void ListDialog::SetSelectedIndex(int index) {
    const int count = static_cast<int>(listConfig.labels.size());
    if (index < 0 || index >= count) {
        selectedIndex = -1;
        return;
    }
    selectedIndex = index;
    // Only the visible window is drawn, so scroll to the pick.
    if (index < scrollOffset) {
        scrollOffset = index;
    } else if (index >= scrollOffset + visibleItems) {
        scrollOffset = index - visibleItems + 1;
    }
    if (scrollOffset < 0) scrollOffset = 0;
}

SDL_Rect ListDialog::GetRowRect(int index) const {
    if (index < scrollOffset || index >= scrollOffset + visibleItems ||
        index >= static_cast<int>(listConfig.labels.size())) {
        return {0, 0, 0, 0};
    }
    return {listConfig.listBoxRect.x,
            listConfig.listBoxRect.y + (index - scrollOffset) * rowHeight,
            listConfig.listBoxRect.w, rowHeight};
}

void ListDialog::ActivateRow(int index) {
    if (index < 0) return;
    if (listConfig.activateOnClick) {
        // A toggle list has nothing to confirm, so acting must not dismiss it.
        if (listConfig.onItemSelected) listConfig.onItemSelected(index);
        return;
    }
    OnItemSelected(index);
}

void ListDialog::OnItemSelected(int index) {
    if (listConfig.onItemSelected && index >= 0) {
        listConfig.onItemSelected(index);
    }
    Hide();
} 

bool ListDialog::HandleEvent(SDL_Event *event) {
    bool handled = Dialog::HandleEvent(event);
    if (!IsVisible()) return handled;

    if (event->type == SDL_MOUSEMOTION) {
        mousePos.x = event->motion.x;
        mousePos.y = event->motion.y;
    }

    if (event->type == SDL_MOUSEWHEEL) {
        
        int wheelY = event->wheel.y;

        if (mousePos.x >= listConfig.listBoxRect.x && 
            mousePos.x <= listConfig.listBoxRect.x + listConfig.listBoxRect.w &&
            mousePos.y >= listConfig.listBoxRect.y &&
            mousePos.y <= listConfig.listBoxRect.y + listConfig.listBoxRect.h) {
            
            if (wheelY > 0) {
                if (scrollOffset > 0) {
                    scrollOffset--;
                }
            }
            else if (wheelY < 0) {
                if (scrollOffset + visibleItems < static_cast<int>(listConfig.labels.size())) {
                    scrollOffset++;
                }
            }
        }
    }

    if (event->type == SDL_MOUSEBUTTONDOWN) {
        if (event->button.x >= listConfig.listBoxRect.x && 
            event->button.x <= listConfig.listBoxRect.x + listConfig.listBoxRect.w &&
            event->button.y >= listConfig.listBoxRect.y &&
            event->button.y <= listConfig.listBoxRect.y + listConfig.listBoxRect.h) {
            
            int clickedIndex = GetIndexAtPosition(event->button.x, event->button.y);
            if (clickedIndex >= 0) {
                selectedIndex = clickedIndex;
                if (listConfig.activateOnClick) {
                    ActivateRow(clickedIndex);
                }
            }
        }
    }

    if (event->type == SDL_KEYDOWN) {
        if (event->key.keysym.sym == SDLK_ESCAPE) {
            Hide();
        }
        else if (event->key.keysym.sym == SDLK_RETURN && selectedIndex >= 0) {
            ActivateRow(selectedIndex);
        }
        else if (event->key.keysym.sym == SDLK_UP) {
            handled = true;
            if (selectedIndex > 0) {
                selectedIndex--;
                if (selectedIndex < scrollOffset) {
                    scrollOffset = selectedIndex;
                }
            }
        }
        else if (event->key.keysym.sym == SDLK_DOWN) {
            handled = true;
            if (selectedIndex < static_cast<int>(listConfig.labels.size()) - 1) {
                selectedIndex++;
                if (selectedIndex >= scrollOffset + visibleItems) {
                    scrollOffset = selectedIndex - visibleItems + 1;
                }
            }
        }
    }
    return handled;
}

int ListDialog::GetIndexAtPosition(int x, int y) const {
    if (x >= listConfig.listBoxRect.x && 
        x <= listConfig.listBoxRect.x + listConfig.listBoxRect.w &&
        y >= listConfig.listBoxRect.y) {
        
        int relativeY = y - listConfig.listBoxRect.y;
        int index = scrollOffset + (relativeY / rowHeight);
        
        if (index >= 0 && index < static_cast<int>(listConfig.labels.size())) {
            return index;
        }
    }
    return -1;
}