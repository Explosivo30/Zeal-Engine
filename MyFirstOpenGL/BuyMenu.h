#pragma once
#include "Shop.h"
#include "Assets.h"
#include <imgui.h>

// Presentation only: transactions and inventory rules belong to BuySession.
class BuyMenu {
public:
    BuyMenu(BuySession& session,AssetManager& assets);
    bool IsOpen() const { return open; }
    void Open() { open=true;category.clear();feedback.clear();feedbackError=false; }
    void Close() { open=false; }
    void Draw();
    void DrawHUD(ImDrawList& draw,ImVec2 origin,ImVec2 size) const;
private:
    BuySession& session;
    AssetManager& assets;
    bool open=false,feedbackError=false;
    std::string inspected,category,feedback;
    void ChooseCategory(const ShopCategory& value);
    void Back();
    void HandleNumbers();
    void Purchase(const ShopItem& item);
    void Details(const ShopItem& item,ImVec2 position,ImVec2 size,float scale);
    void Loadout(ImVec2 position,ImVec2 size,float scale);
};
