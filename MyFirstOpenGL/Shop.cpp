#include "Shop.h"
#include <json.hpp>
#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace {
void Check(bool valid,const std::string& message) {
    if(!valid)throw std::runtime_error("Shop catalog: "+message);
}
std::string Id(const nlohmann::json& value) {
    const auto id=value.at("id").get<std::string>();
    Check(!id.empty()&&id.size()<=64,"ID is empty or too long");
    for(unsigned char c:id)Check((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_',"Invalid ID: "+id);
    return id;
}
std::string Label(const nlohmann::json& value,const char* field,size_t limit=80) {
    auto text=value.at(field).get<std::string>();
    Check(!text.empty()&&text.size()<=limit,"Invalid text in field: "+std::string(field));
    return text;
}
std::string Resource(const nlohmann::json& value,const char* field,const char* extension) {
    const auto text=Label(value,field,512);const std::filesystem::path path(text);
    Check(!path.is_absolute()&&!path.has_root_name()&&path.extension()==extension,"Invalid asset path: "+text);
    for(const auto& part:path)Check(part!="..","Asset path is outside the project");
    return text;
}
}
ShopCatalog ShopCatalog::Load(const std::filesystem::path& path) {
    std::ifstream file(path);Check(bool(file),"Could not open "+path.string());
    const auto data=nlohmann::json::parse(file);
    Check(data.at("format")=="myengine-shop"&&data.at("version")==1,"Unsupported catalog version");
    ShopCatalog result;result.startingMoney=data.at("startingMoney").get<int>();
    Check(data.at("startingMoney").is_number_integer(),"Starting balance must be an integer");
    Check(result.startingMoney>=0&&result.startingMoney<=100000,"Starting balance is out of range");
    result.previewPrefab=Resource(data,"previewPrefab",".prefab");
    std::unordered_set<std::string> slots,categories,items;
    for(const auto& value:data.at("slots")) {
        ShopSlot slot{Id(value),Label(value,"name"),value.at("capacity").get<int>()};
        Check(value.at("capacity").is_number_integer(),"Slot capacity must be an integer");
        Check(slots.insert(slot.id).second&&slot.capacity>0&&slot.capacity<=8,"Duplicate slot or invalid capacity");
        result.slots.push_back(std::move(slot));
    }
    for(const auto& value:data.at("categories")) {
        ShopCategory category{Id(value),Label(value,"name")};
        Check(categories.insert(category.id).second,"Duplicate category");result.categories.push_back(std::move(category));
    }
    Check(!slots.empty()&&!categories.empty()&&categories.size()<=6,"Expected at least one slot and between one and six categories");
    for(const auto& value:data.at("items")) {
        ShopItem item;item.id=Id(value);item.name=Label(value,"name");
        item.category=value.at("category").get<std::string>();item.slot=value.at("slot").get<std::string>();
        item.price=value.at("price").get<int>();item.prefab=Resource(value,"prefab",".prefab");
        Check(value.at("price").is_number_integer(),"Price must be an integer");
        item.thumbnail=Resource(value,"thumbnail",".png");item.description=Label(value,"description",500);
        Check(items.insert(item.id).second,"Duplicate item: "+item.id);
        Check(categories.count(item.category)&&slots.count(item.slot),"Unknown category or slot for item: "+item.id);
        Check(item.price>0&&item.price<=100000,"Price out of range for item: "+item.id);
        result.items.push_back(std::move(item));
    }
    Check(!items.empty()&&items.size()<=128,"Expected between one and 128 items");
    return result;
}
const ShopItem* ShopCatalog::Find(const std::string& id) const {
    for(const auto& item:items)if(item.id==id)return &item;return nullptr;
}
const ShopSlot* ShopCatalog::Slot(const std::string& id) const {
    for(const auto& slot:slots)if(slot.id==id)return &slot;return nullptr;
}
const char* PurchaseMessage(PurchaseResult result) {
    switch(result) {
    case PurchaseResult::Ready:return "Available";
    case PurchaseResult::AlreadyOwned:return "Already in your inventory";
    case PurchaseResult::SlotFull:return "Refund the weapon in this slot to replace it";
    case PurchaseResult::InsufficientFunds:return "Insufficient funds";
    case PurchaseResult::NotOwned:return "You do not own this item";
    case PurchaseResult::Used:return "Used items cannot be refunded";
    default:return "Unknown item";
    }
}
BuySession::BuySession(ShopCatalog data):catalog(std::move(data)),money(catalog.startingMoney){}
bool BuySession::Owns(const std::string& id) const {
    return std::any_of(inventory.begin(),inventory.end(),[&](const auto& item){return item.id==id;});
}
PurchaseResult BuySession::CanBuy(const std::string& id) const {
    const auto* item=catalog.Find(id);if(!item)return PurchaseResult::UnknownItem;
    if(Owns(id))return PurchaseResult::AlreadyOwned;
    int count=0;for(const auto& owned:inventory)if(catalog.Find(owned.id)->slot==item->slot)++count;
    const auto* slot=catalog.Slot(item->slot);
    if(!slot||count>=slot->capacity)return PurchaseResult::SlotFull;
    return money<item->price?PurchaseResult::InsufficientFunds:PurchaseResult::Ready;
}
PurchaseResult BuySession::Buy(const std::string& id) {
    const auto result=CanBuy(id);if(result!=PurchaseResult::Ready)return result;
    // Allocate before mutating the balance: a failed allocation leaves it intact.
    inventory.push_back({id,false});money-=catalog.Find(id)->price;Equip(id);return result;
}
PurchaseResult BuySession::Refund(const std::string& id) {
    auto found=std::find_if(inventory.begin(),inventory.end(),[&](const auto& item){return item.id==id;});
    if(found==inventory.end())return PurchaseResult::NotOwned;
    if(found->used)return PurchaseResult::Used;
    money+=catalog.Find(id)->price;inventory.erase(found);
    if(active==id)active=inventory.empty()?"":inventory.back().id;
    return PurchaseResult::Ready;
}
void BuySession::RefundAll() {
    // Refund() erases elements, so collect stable IDs before touching the vector.
    std::vector<std::string> ids;for(const auto& item:inventory)if(!item.used)ids.push_back(item.id);
    for(const auto& id:ids)Refund(id);
}
bool BuySession::Equip(const std::string& id) { if(!Owns(id))return false;active=id;return true; }
bool BuySession::EquipSlot(const std::string& slot) {
    for(const auto& item:inventory)if(catalog.Find(item.id)->slot==slot)return Equip(item.id);return false;
}
void BuySession::MarkUsed(const std::string& id) { for(auto& item:inventory)if(item.id==id)item.used=true; }
