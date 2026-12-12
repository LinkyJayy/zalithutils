// Trash for deleted editor levels (like the Recycle Bin / Trash): deleting one
// of your levels moves it to the trash, where it can be restored or deleted
// for good. Old items are emptied automatically after a number of days.
#include "ZalithUtils.hpp"
#include <Geode/modify/GameLevelManager.hpp>
#include <Geode/modify/LevelBrowserLayer.hpp>
#include <Geode/utils/file.hpp>
#include <asp/fs.hpp>
#include <algorithm>
#include <ctime>

using namespace zu;

namespace {

struct TrashItem {
    std::string id;      // file name without extension
    std::string name;
    int64_t deleted = 0; // unix time
    int64_t objects = 0;
    asp::fs::Path path;
};

asp::fs::Path trashDir() {
    auto dir = Mod::get()->getSaveDir() / "trash";
    (void)geode::utils::file::createDirectoryAll(dir);
    return dir;
}

std::vector<TrashItem> loadTrash() {
    std::vector<TrashItem> items;
    auto files = geode::utils::file::readDirectory(trashDir());
    if (!files) return items;
    for (auto const& path : files.unwrap()) {
        auto str = path.string();
        if (str.size() < 5 || str.substr(str.size() - 5) != ".json") continue;
        auto text = geode::utils::file::readString(path);
        if (!text) continue;
        auto json = matjson::parse(text.unwrap());
        if (!json) continue;
        auto const& v = json.unwrap();
        TrashItem item;
        item.path = path;
        auto slash = str.find_last_of("/\\");
        item.id = str.substr(slash == std::string::npos ? 0 : slash + 1);
        item.id = item.id.substr(0, item.id.size() - 5);
        item.name = v["name"].asString().unwrapOr("Unnamed");
        item.deleted = v["deleted"].asInt().unwrapOr(0);
        item.objects = v["objects"].asInt().unwrapOr(0);
        items.push_back(std::move(item));
    }
    // Newest first
    std::sort(items.begin(), items.end(), [](auto const& a, auto const& b) { return a.deleted > b.deleted; });
    return items;
}

void removeItem(TrashItem const& item) {
    (void)asp::fs::removeFile(item.path);
}

// Local levels don't always have their object count filled in, so count them.
int64_t countObjects(GJGameLevel* level) {
    int64_t count = level->m_objectCount.value();
    if (count > 0 || level->m_levelString.empty()) return count;
    auto data = ZipUtils::decompressString(level->m_levelString, false, 0);
    if (data.empty()) return 0;
    count = std::count(data.begin(), data.end(), ';');
    return std::max<int64_t>(count - 1, 0); // the first entry is the level's settings
}

bool moveToTrash(GJGameLevel* level) {
    auto dict = new DS_Dictionary();
    level->encodeWithCoder(dict);
    std::string data = dict->saveRootSubDictToString();
    delete dict;
    if (data.empty()) return false;

    auto now = static_cast<int64_t>(std::time(nullptr));
    static int counter = 0;
    auto id = fmt::format("{}-{}", now, counter++);
    auto json = matjson::makeObject({
        {"name", std::string(level->m_levelName)},
        {"deleted", now},
        {"objects", countObjects(level)},
        {"data", data},
    });
    return geode::utils::file::writeStringSafe(trashDir() / fmt::format("{}.json", id), json.dump(matjson::NO_INDENTATION)).isOk();
}

GJGameLevel* restoreItem(TrashItem const& item) {
    auto text = geode::utils::file::readString(item.path);
    if (!text) return nullptr;
    auto json = matjson::parse(text.unwrap());
    if (!json) return nullptr;
    auto data = json.unwrap()["data"].asString().unwrapOr("");
    if (data.empty()) return nullptr;

    auto dict = new DS_Dictionary();
    GJGameLevel* level = nullptr;
    if (dict->loadRootSubDictFromString(data)) level = GJGameLevel::createWithCoder(dict);
    delete dict;
    if (!level) return nullptr;

    level->m_levelType = GJLevelType::Editor;
    LocalLevelManager::get()->m_localLevels->insertObject(level, 0);
    removeItem(item);
    return level;
}

// Empty items older than the "Empty Trash After" setting.
void purgeOld() {
    auto days = Mod::get()->getSettingValue<int64_t>("trash-days");
    if (days <= 0) return;
    auto cutoff = static_cast<int64_t>(std::time(nullptr)) - days * 86400;
    for (auto const& item : loadTrash()) {
        if (item.deleted > 0 && item.deleted < cutoff) removeItem(item);
    }
}

std::string timeAgo(int64_t when) {
    auto secs = static_cast<int64_t>(std::time(nullptr)) - when;
    if (secs < 60) return "just now";
    if (secs < 3600) return fmt::format("{} min ago", secs / 60);
    if (secs < 86400) return fmt::format("{} h ago", secs / 3600);
    auto days = secs / 86400;
    return fmt::format("{} day{} ago", days, days == 1 ? "" : "s");
}

// Reload "My Levels" if it is open, so restored levels show up.
void refreshLevelBrowser() {
    auto scene = CCDirector::sharedDirector()->getRunningScene();
    if (!scene) return;
    if (auto browser = scene->getChildByType<LevelBrowserLayer>(0)) {
        if (browser->m_searchObject) browser->loadPage(browser->m_searchObject);
    }
}

class TrashPopup : public Popup {
protected:
    CCNode* m_listHolder = nullptr;
    CCLabelBMFont* m_info = nullptr;

    bool init() {
        if (!Popup::init(380.f, 270.f)) return false;
        this->setTitle("Trash");

        m_listHolder = CCNode::create();
        m_listHolder->setContentSize({340.f, 175.f});
        m_listHolder->setAnchorPoint({0.5f, 0.5f});
        m_mainLayer->addChildAtPosition(m_listHolder, Anchor::Center, {0.f, 5.f});

        m_info = CCLabelBMFont::create("", "chatFont.fnt");
        m_info->setScale(0.55f);
        m_info->setOpacity(190);
        m_mainLayer->addChildAtPosition(m_info, Anchor::Bottom, {-70.f, 22.f});

        auto menu = CCMenu::create();
        menu->ignoreAnchorPointForPosition(false);
        menu->setContentSize(m_mainLayer->getContentSize());
        m_mainLayer->addChildAtPosition(menu, Anchor::Center, {0.f, 0.f}, false);
        auto emptySpr = ButtonSprite::create("Empty Trash", "goldFont.fnt", "GJ_button_06.png", 0.7f);
        auto emptyBtn = CCMenuItemExt::createSpriteExtra(emptySpr, [this](auto) { this->onEmpty(); });
        menu->addChildAtPosition(emptyBtn, Anchor::Bottom, {110.f, 22.f});

        this->rebuild();
        return true;
    }

    static constexpr size_t ROWS_PER_PAGE = 4;
    size_t m_page = 0;

    void rebuild() {
        m_listHolder->removeAllChildren();
        auto items = loadTrash();

        auto days = Mod::get()->getSettingValue<int64_t>("trash-days");
        m_info->setString(days > 0
            ? fmt::format("{} item{} - emptied after {} days", items.size(), items.size() == 1 ? "" : "s", days).c_str()
            : fmt::format("{} item{}", items.size(), items.size() == 1 ? "" : "s").c_str());

        auto size = m_listHolder->getContentSize();
        auto bg = CCScale9Sprite::create("square02_001.png", {0.f, 0.f, 80.f, 80.f});
        bg->setColor({0, 0, 0});
        bg->setOpacity(70);
        bg->setContentSize(size + CCSize{6.f, 6.f});
        bg->setPosition(size / 2.f);
        m_listHolder->addChild(bg);

        if (items.empty()) {
            auto empty = CCLabelBMFont::create("The trash is empty", "goldFont.fnt");
            empty->setScale(0.6f);
            empty->setPosition(size / 2.f);
            m_listHolder->addChild(empty);
            return;
        }

        size_t pages = (items.size() + ROWS_PER_PAGE - 1) / ROWS_PER_PAGE;
        m_page = std::min(m_page, pages - 1);
        size_t first = m_page * ROWS_PER_PAGE;
        size_t last = std::min(items.size(), first + ROWS_PER_PAGE);

        auto menu = CCMenu::create();
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint({0.f, 0.f});
        menu->setContentSize(size);
        menu->setPosition({0.f, 0.f});
        m_listHolder->addChild(menu, 5);

        float rowH = size.height / ROWS_PER_PAGE;
        for (size_t i = first; i < last; i++) {
            auto const& item = items[i];
            float y = size.height - rowH * ((i - first) + 0.5f);

            auto name = CCLabelBMFont::create(item.name.c_str(), "bigFont.fnt");
            name->setAnchorPoint({0.f, 0.5f});
            name->setScale(std::min(0.5f, 170.f / std::max(1.f, name->getContentSize().width)));
            name->setPosition({12.f, y + 7.f});
            m_listHolder->addChild(name, 2);

            auto infoText = item.objects > 0
                ? fmt::format("{} objects  -  deleted {}", item.objects, timeAgo(item.deleted))
                : fmt::format("deleted {}", timeAgo(item.deleted));
            auto info = CCLabelBMFont::create(infoText.c_str(), "goldFont.fnt");
            info->setAnchorPoint({0.f, 0.5f});
            info->setScale(0.35f);
            info->setPosition({12.f, y - 9.f});
            m_listHolder->addChild(info, 2);

            auto restoreSpr = ButtonSprite::create("Restore", "goldFont.fnt", "GJ_button_01.png", 0.6f);
            restoreSpr->setScale(0.75f);
            auto restore = CCMenuItemExt::createSpriteExtra(restoreSpr, [this, item](auto) {
                if (auto level = restoreItem(item)) {
                    notify(fmt::format("Restored \"{}\"", std::string(level->m_levelName)), NotificationIcon::Success);
                    refreshLevelBrowser();
                } else {
                    notify("Couldn't restore this level", NotificationIcon::Error);
                }
                this->rebuild();
            });
            restore->setPosition({size.width - 105.f, y});
            menu->addChild(restore);

            auto deleteSpr = ButtonSprite::create("Delete", "goldFont.fnt", "GJ_button_06.png", 0.6f);
            deleteSpr->setScale(0.75f);
            auto del = CCMenuItemExt::createSpriteExtra(deleteSpr, [this, item](auto) {
                createQuickPopup("Delete Forever",
                    fmt::format("Permanently delete <cy>{}</c>? This <cr>can't be undone</c>.", item.name),
                    "Cancel", "Delete", [this, item](auto, bool yes) {
                        if (!yes) return;
                        removeItem(item);
                        this->rebuild();
                    });
            });
            del->setPosition({size.width - 38.f, y});
            menu->addChild(del);

            if (i + 1 < last) {
                auto line = CCLayerColor::create({0, 0, 0, 60}, size.width - 16.f, 1.f);
                line->setPosition({8.f, y - rowH / 2.f});
                m_listHolder->addChild(line, 1);
            }
        }

        // Page arrows (only when there's more than one page)
        if (pages > 1) {
            for (int dir : {-1, 1}) {
                auto spr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
                spr->setScale(0.45f);
                spr->setFlipX(dir > 0);
                auto btn = CCMenuItemExt::createSpriteExtra(spr, [this, dir, pages](auto) {
                    m_page = (m_page + pages + dir) % pages;
                    this->rebuild();
                });
                btn->setPosition({dir < 0 ? -12.f : size.width + 12.f, size.height / 2.f});
                menu->addChild(btn);
            }
            auto pageLabel = CCLabelBMFont::create(fmt::format("{}/{}", m_page + 1, pages).c_str(), "goldFont.fnt");
            pageLabel->setScale(0.4f);
            pageLabel->setPosition({size.width / 2.f, -10.f});
            m_listHolder->addChild(pageLabel, 2);
        }
    }

    void onEmpty() {
        auto count = loadTrash().size();
        if (count == 0) return;
        createQuickPopup("Empty Trash",
            fmt::format("Permanently delete <cy>{}</c> level{}? This <cr>can't be undone</c>.", count, count == 1 ? "" : "s"),
            "Cancel", "Empty", [this](auto, bool yes) {
                if (!yes) return;
                for (auto const& item : loadTrash()) removeItem(item);
                this->rebuild();
            });
    }

public:
    static TrashPopup* create() {
        auto ret = new TrashPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

}

// Deleting one of your levels puts a copy in the trash first.
class $modify(ZUGameLevelManager, GameLevelManager) {
    void deleteLevel(GJGameLevel* level) {
        if (level && level->m_levelType == GJLevelType::Editor && Mod::get()->getSettingValue<bool>("trash-enabled")) {
            if (!moveToTrash(level)) log::warn("Couldn't move level \"{}\" to the trash", std::string(level->m_levelName));
        }
        GameLevelManager::deleteLevel(level);
    }
};

// Trash button in "My Levels".
class $modify(ZULevelBrowserLayer, LevelBrowserLayer) {
    bool init(GJSearchObject* search) {
        if (!LevelBrowserLayer::init(search)) return false;
        if (!search || search->m_searchType != SearchType::MyLevels) return true;

        auto spr = CircleButtonSprite::createWithSpriteFrameName("ZU_trashIcon.png"_spr, 1.f, CircleBaseColor::Gray, CircleBaseSize::Small);
        if (!spr) return true;
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(ZULevelBrowserLayer::onZUTrash));
        btn->setID("trash-button"_spr);

        if (auto menu = this->getChildByID("bottom-left-menu")) {
            menu->addChild(btn);
            menu->updateLayout();
        } else {
            auto own = CCMenu::create();
            own->setID("trash-menu"_spr);
            own->setPosition({30.f, 95.f});
            own->addChild(btn);
            this->addChild(own, 10);
        }
        return true;
    }

    void onZUTrash(CCObject*) {
        purgeOld();
        if (auto popup = TrashPopup::create()) popup->show();
    }
};

$on_mod(Loaded) {
    purgeOld();
}
