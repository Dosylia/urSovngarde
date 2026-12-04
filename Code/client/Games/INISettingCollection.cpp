#include <TiltedOnlinePCH.h>

#include <Games/TES.h>

INISettingCollection* INISettingCollection::Get() noexcept
{
    POINTER_SKYRIMSE(INISettingCollection*, settingCollection, 411155, 524557);

    return *settingCollection.Get();
}

/**
 * Get the settings of SkyrimPrefs.ini: the game's INIPrefSettingCollection, which derives from INISettingCollection and keeps its layout.
 *
 * @return The collection, or null before the game made it.
 */
INISettingCollection* INISettingCollection::GetPrefs() noexcept
{
    // INIPrefSettingCollection::GetSingleton in CommonLibVR-NG; on VR the game's own initializer stores the collection there.
    POINTER_SKYRIMSE(INISettingCollection*, prefCollection, 410219, 523673);

    return *prefCollection.Get();
}

/**
 * Find a setting by its name, such as "bLeftHandedMode:VRInput", ignoring case.
 *
 * @param acpName The setting's name and section, joined by a colon.
 * @return The setting, or null when the collection has none of that name.
 */
Setting* INISettingCollection::GetSetting(const char* acpName) noexcept
{
    Entry* pCurrent = &head;

    while (pCurrent)
    {
        // An empty list's head entry holds no setting.
        if (pCurrent->setting && pCurrent->setting->name && _stricmp(acpName, pCurrent->setting->name) == 0)
            return pCurrent->setting;

        pCurrent = pCurrent->next;
    }

    return nullptr;
}
