/*
 * Tryvoha Alert - UI strings (Ukrainian / English)
 * SPDX-License-Identifier: MIT
 */

#include "i18n.h"

#include <atomic>
#include <cstddef>

namespace tryvoha {
namespace {

struct Entry {
    const char* uk;
    const char* en;
};

// Order must match enum class S.
constexpr Entry kStrings[] = {
    /* Title        */ {"Тривога", "Alerts"},
    /* Calm         */ {"Спокійно", "Calm"},
    /* DroneThreat  */ {"Загроза БпЛА", "Drone threat"},
    /* Alert        */ {"Тривога", "Air alert"},
    /* PartialDrone */ {"БпЛА в районах", "Drones: districts"},
    /* PartialAlert */ {"Тривога в районах", "Alert: districts"},
    /* NoApiData    */ {"Немає даних", "No data"},
    /* NotCovered   */ {"Джерело не покриває", "Not covered by source"},
    /* Loading      */ {"Завантаження…", "Loading…"},
    /* Stale        */ {"Дані застаріли", "Data is stale"},
    /* NoConnection */ {"Немає зв’язку", "No connection"},
    /* UpdatedAt    */ {"Оновлено", "Updated"},
    /* ActiveCount  */ {"активних", "active"},
    /* Min          */ {"хв", "min"},
    /* HourMin      */ {"год", "h"},
    /* Last24h      */ {"за 24 год", "last 24 h"},
    /* NavSettings  */ {"Налашт.", "Settings"},
    /* NavRefresh   */ {"Онов.", "Refresh"},
    /* NavMine      */ {"Мій", "Mine"},
    /* NavList      */ {"Список", "List"},
    /* NavAbout     */ {"Інфо", "About"},
    /* NavBack      */ {"Назад", "Back"},
    /* NavOk        */ {"Ok", "Ok"},
    /* NavPick      */ {"Обрати", "Select"},
    /* ChooseLang   */ {"Оберіть мову / Choose language", "Оберіть мову / Choose language"},
    /* SetLanguage  */ {"Мова", "Language"},
    /* SetInterval  */ {"Оновлення", "Refresh"},
    /* SetClock     */ {"Годинник", "Clock"},
    /* SetTimezone  */ {"Часовий пояс", "Time zone"},
    /* SetTheme     */ {"Тема", "Theme"},
    /* SetMyRegion  */ {"Мій регіон", "My region"},
    /* SetAbout     */ {"Про програму", "About"},
    /* ValKyiv      */ {"Київ", "Kyiv"},
    /* ValSystem    */ {"Системний", "System"},
    /* ValDark      */ {"Темна", "Dark"},
    /* ValLight     */ {"Світла", "Light"},
    /* Val24h       */ {"24 год", "24 h"},
    /* Val12h       */ {"12 год", "12 h"},
    /* ValNone      */ {"не обрано", "not set"},
    /* ValSeconds   */ {"с", "s"},
    /* SettingsTitle*/ {"Налаштування", "Settings"},
    /* ListTitle    */ {"Регіони", "Regions"},
    /* AboutTitle   */ {"Про програму", "About"},
    /* AboutLine1   */ {"Дані: Tryvoha.online (tryvoha.online)", "Data: Tryvoha.online (tryvoha.online)"},
    /* AboutLine2   */ {"Карта: Natural Earth (суспільне надбання)", "Map: Natural Earth (public domain)"},
    /* AboutLine3   */ {"Неофіційне джерело. Для безпеки спирайтесь на офіційні канали тривог.",
                        "Unofficial source. For your safety rely on official alert channels."},
    /* ToastAlertIn */ {"Тривога:", "Alert:"},
    /* ToastClearIn */ {"Відбій:", "All clear:"},
    /* ToastHoldEsc */ {"Утримуйте ESC для виходу", "Hold ESC to exit"},
    /* ToastMineSet */ {"Мій регіон:", "My region:"},
    /* ToastMineClr */ {"Мій регіон скинуто", "My region cleared"},
};

static_assert(sizeof(kStrings) / sizeof(kStrings[0]) == static_cast<std::size_t>(S::Count_),
              "string table must match enum S");

std::atomic<int> g_lang{static_cast<int>(Lang::Uk)};

} // namespace

Lang language() {
    return static_cast<Lang>(g_lang.load());
}

void set_language(Lang lang) {
    g_lang.store(static_cast<int>(lang));
}

const char* tr(S id) {
    const auto& entry = kStrings[static_cast<std::size_t>(id)];
    return language() == Lang::Uk ? entry.uk : entry.en;
}

const char* region_name(const char* name_uk, const char* name_en) {
    return language() == Lang::Uk ? name_uk : name_en;
}

} // namespace tryvoha
