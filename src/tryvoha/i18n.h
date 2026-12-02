/*
 * Tryvoha Alert - UI strings (Ukrainian / English)
 * SPDX-License-Identifier: MIT
 */

#pragma once

namespace tryvoha {

enum class Lang { Uk = 0, En = 1 };

enum class S {
    Title,
    Calm,
    DroneThreat,
    Alert,
    PartialDrone,
    PartialAlert,
    NoApiData,
    NotCovered,
    Loading,
    Stale,
    NoConnection,
    UpdatedAt,
    ActiveCount,
    Min,
    HourMin,
    Last24h,
    NavSettings,
    NavRefresh,
    NavMine,
    NavList,
    NavAbout,
    NavBack,
    NavOk,
    NavPick,
    ChooseLanguage,
    SetLanguage,
    SetInterval,
    SetClock,
    SetTimezone,
    SetTheme,
    SetMyRegion,
    SetAbout,
    ValKyiv,
    ValSystem,
    ValDark,
    ValLight,
    Val24h,
    Val12h,
    ValNone,
    ValSeconds,
    SettingsTitle,
    ListTitle,
    AboutTitle,
    AboutLine1,
    AboutLine2,
    AboutLine3,
    ToastAlertIn,
    ToastClearIn,
    ToastHoldEsc,
    ToastMyRegionSet,
    ToastMyRegionCleared,
    Count_
};

Lang language();
void set_language(Lang lang);
const char* tr(S id);
const char* region_name(const char* name_uk, const char* name_en);

} // namespace tryvoha
