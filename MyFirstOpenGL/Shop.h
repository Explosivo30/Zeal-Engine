#pragma once
#include <filesystem>
#include <string>
#include <vector>

// Game data and purchase rules deliberately have no renderer or ImGui dependency.
struct ShopSlot { std::string id, name; int capacity=1; };
struct ShopCategory { std::string id, name; };
struct ShopItem {
    std::string id, name, category, slot, prefab, thumbnail, description;
    int price=0;
};
class ShopCatalog {
public:
    static ShopCatalog Load(const std::filesystem::path& path);
    const ShopItem* Find(const std::string& id) const;
    const ShopSlot* Slot(const std::string& id) const;
    int startingMoney=16000;
    std::string previewPrefab;
    std::vector<ShopSlot> slots;
    std::vector<ShopCategory> categories;
    std::vector<ShopItem> items;
};
enum class PurchaseResult { Ready, UnknownItem, AlreadyOwned, SlotFull, InsufficientFunds, NotOwned, Used };
const char* PurchaseMessage(PurchaseResult result);
struct PurchasedItem { std::string id; bool used=false; };

// One local training session. A future round/server can own this instead of Editor.
class BuySession {
public:
    explicit BuySession(ShopCatalog catalog);
    const ShopCatalog& Catalog() const { return catalog; }
    int Money() const { return money; }
    const std::vector<PurchasedItem>& Inventory() const { return inventory; }
    const std::string& ActiveItem() const { return active; }
    bool Owns(const std::string& id) const;
    PurchaseResult CanBuy(const std::string& id) const;
    PurchaseResult Buy(const std::string& id);
    PurchaseResult Refund(const std::string& id);
    void RefundAll();
    bool Equip(const std::string& id);
    bool EquipSlot(const std::string& slot);
    void MarkUsed(const std::string& id);
private:
    ShopCatalog catalog;
    int money;
    std::vector<PurchasedItem> inventory;
    std::string active;
};
