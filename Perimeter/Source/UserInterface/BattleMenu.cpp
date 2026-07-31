
#include "StdAfx.h"
#include "Config.h"
#include "Runtime.h"
#include "terra.h"
#include "GenericControls.h"
#include "Universe.h"
#include "UniverseInterface.h"
#include "GameShell.h"
#include "AudioPlayer.h"
#include "PerimeterShellUI.h"
#include "Controls.h"
#include "../Sound/PerimeterSound.h"
#include "GraphicsOptions.h"
#include "integrations.h"

#include "Silicon.h"
#include "HistoryScene.h"
#include "BGScene.h"
#include "MonoSelect.h"
#include "../HT/ht.h"
#include "qd_textdb.h"
#include "BelligerentSelect.h"
#include "files/files.h"
#include "ExtendedBattleRules.h"
#include "MainMenu.h"

extern MusicPlayer gb_Music;
extern MissionDescription missionToExec;
extern BGScene bgScene;

std::vector<MissionDescription> battleMaps;
MonoSelect battleColors;
bool flagNeedRefresh = false;

//We can only show 4 simultaneous player in UI, so we use paging to allow seeing more
int battlePlayersPage = 0;

// Extended Battle pre-match settings panel. It reuses native controls and
// presents two vertically scrollable pages so future settings cannot fall
// outside the Battle window.
static int eb7SettingsPage = 0;
static bool eb7SettingsCreated = false;

static int eb7ParseInt(CEditWindow* edit, int fallback)
{
    if(!edit || edit->isEmptyText()) return fallback;
    char* end = nullptr;
    const long value = strtol(edit->GetText(), &end, 10);
    return (end && *end == 0) ? static_cast<int>(value) : fallback;
}

static void eb7ShowSetting(int id, bool show)
{
    CShellWindow* wnd = _shellIconManager.GetWnd(id);
    if(wnd) wnd->Show(show);
}

static bool eb7SelectedMap()
{
    return extended_battle::isEnterpriseWorld(missionToExec.worldName());
}

static void eb7LayoutSettings()
{
    if(!eb7SettingsCreated) return;
    CShellWindow* panel = _shellIconManager.GetWnd(SQSH_MM_EB7_SETTINGS_PANEL);
    CShellWindow* mapText = _shellIconManager.GetWnd(SQSH_MM_BATTLE_MAP_DESCR_TXT);
    if(!panel || !mapText) return;
    panel->x = mapText->x;
    panel->y = mapText->y + mapText->sy * 0.44f;
    panel->sx = mapText->sx;
    panel->sy = mapText->sy * 0.54f;
    const float fieldX = panel->x + panel->sx * 0.55f;
    const float fieldW = panel->sx * 0.34f;
    const float rowH = std::max(22.0f, panel->sy * 0.22f);
    const float fieldH = std::max(20.0f, rowH * 0.72f);
    const int page0[] = {SQSH_MM_EB7_UNIT_CAP_INPUT, SQSH_MM_EB7_BUILD_INPUT, SQSH_MM_EB7_TERRAIN_INPUT};
    const int page1[] = {SQSH_MM_EB7_MAP_PRESSURE_COMBO, SQSH_MM_EB7_SURVIVAL_COMBO};
    for(int i = 0; i < 3; ++i) {
        CShellWindow* wnd = _shellIconManager.GetWnd(page0[i]);
        if(wnd) { wnd->x = fieldX; wnd->y = panel->y + 30 + i*rowH; wnd->sx = fieldW; wnd->sy = fieldH; }
    }
    for(int i = 0; i < 2; ++i) {
        CShellWindow* wnd = _shellIconManager.GetWnd(page1[i]);
        if(wnd) { wnd->x = fieldX; wnd->y = panel->y + 30 + i*rowH; wnd->sx = fieldW; wnd->sy = fieldH; }
    }
    CShellWindow* up = _shellIconManager.GetWnd(SQSH_MM_EB7_SETTINGS_SCROLL_UP);
    CShellWindow* down = _shellIconManager.GetWnd(SQSH_MM_EB7_SETTINGS_SCROLL_DOWN);
    if(up) { up->x = panel->x + panel->sx - 24; up->y = panel->y + 8; up->sx = 20; up->sy = 20; }
    if(down) { down->x = panel->x + panel->sx - 24; down->y = panel->y + panel->sy - 28; down->sx = 20; down->sy = 20; }
}

static void eb7RefreshSettingsVisibility()
{
    const bool enabled = eb7SelectedMap();
    eb7ShowSetting(SQSH_MM_EB7_SETTINGS_PANEL, enabled);
    eb7ShowSetting(SQSH_MM_EB7_SETTINGS_SCROLL_UP, enabled);
    eb7ShowSetting(SQSH_MM_EB7_SETTINGS_SCROLL_DOWN, enabled);
    const bool core = enabled && eb7SettingsPage == 0;
    eb7ShowSetting(SQSH_MM_EB7_UNIT_CAP_INPUT, core);
    eb7ShowSetting(SQSH_MM_EB7_BUILD_INPUT, core);
    eb7ShowSetting(SQSH_MM_EB7_TERRAIN_INPUT, core);
    const bool challenge = enabled && eb7SettingsPage == 1;
    eb7ShowSetting(SQSH_MM_EB7_MAP_PRESSURE_COMBO, challenge);
    eb7ShowSetting(SQSH_MM_EB7_SURVIVAL_COMBO, challenge);
    CShellWindow* survival = _shellIconManager.GetWnd(SQSH_MM_EB7_SURVIVAL_COMBO);
    if(survival) survival->Enable(extended_battle::isEnterpriseSurvivalWorld(missionToExec.worldName()));
    eb7LayoutSettings();
}

static void eb7SettingsHandler(CShellWindow* pWnd, InterfaceEventCode code, int param)
{
    if(code == EVENT_WHEEL) {
        eb7SettingsPage = param > 0 ? 0 : 1;
        eb7RefreshSettingsVisibility();
        return;
    }
    if(code != EVENT_DRAWWND || !pWnd->isVisible()) return;
    terRenderDevice->DrawRectangle(xm::round(pWnd->x), xm::round(pWnd->y), xm::round(pWnd->sx), xm::round(pWnd->sy), sColor4c(8,28,34,205), 0);
    CTextWindow* templateText = dynamic_cast<CTextWindow*>(_shellIconManager.GetWnd(SQSH_MM_BATTLE_MAP_DESCR_TXT));
    if(templateText) terRenderDevice->SetFont(templateText->m_hFont);
    const sColor4f titleColor(0.65f, 0.95f, 1.0f, 1.0f);
    const sColor4f textColor(0.9f, 0.95f, 0.95f, 1.0f);
    terRenderDevice->OutText(xm::round(pWnd->x + 10), xm::round(pWnd->y + 8),
        eb7SettingsPage == 0 ? "EB7 Match Rules 1/2" : "EB7 Challenge Rules 2/2", titleColor);
    const float rowH = std::max(22.0f, pWnd->sy * 0.22f);
    if(eb7SettingsPage == 0) {
        terRenderDevice->OutText(xm::round(pWnd->x + 10), xm::round(pWnd->y + 34), "Unit capacity (100-5000)", textColor);
        terRenderDevice->OutText(xm::round(pWnd->x + 10), xm::round(pWnd->y + 34 + rowH), "Build Masters (0-5)", textColor);
        terRenderDevice->OutText(xm::round(pWnd->x + 10), xm::round(pWnd->y + 34 + rowH*2), "Terrain Masters (auto total 5)", textColor);
    } else {
        terRenderDevice->OutText(xm::round(pWnd->x + 10), xm::round(pWnd->y + 34), "Map pressure", textColor);
        terRenderDevice->OutText(xm::round(pWnd->x + 10), xm::round(pWnd->y + 34 + rowH), "Survival pressure", textColor);
    }
    // Visible two-page scrollbar.
    const float trackX = pWnd->x + pWnd->sx - 15;
    const float trackY = pWnd->y + 32;
    const float trackH = std::max(24.0f, pWnd->sy - 64);
    terRenderDevice->DrawRectangle(xm::round(trackX), xm::round(trackY), 6, xm::round(trackH), sColor4c(60,90,96,190), 0);
    terRenderDevice->DrawRectangle(xm::round(trackX-2), xm::round(trackY + eb7SettingsPage*(trackH*0.5f)), 10,
        xm::round(trackH*0.5f), sColor4c(120,220,230,235), 0);
    terRenderDevice->SetFont(nullptr);
}

static void eb7SettingsScrollHandler(CShellWindow* pWnd, InterfaceEventCode code, int param)
{
    if((code == EVENT_UNPRESSED || code == EVENT_RUNPRESSED) && intfCanHandleInput()) {
        eb7SettingsPage = pWnd->ID == SQSH_MM_EB7_SETTINGS_SCROLL_UP ? 0 : 1;
        eb7RefreshSettingsVisibility();
    }
}

static void eb7CreateSettingsControls()
{
    if(eb7SettingsCreated && _shellIconManager.GetWnd(SQSH_MM_EB7_SETTINGS_PANEL)) return;
    eb7SettingsCreated = false;
    CShellWindow* parent = _shellIconManager.GetWnd(SQSH_MM_BATTLE_SCR);
    CShellWindow* editTemplate = _shellIconManager.GetWnd(SQSH_MM_PROFILE_NAME_INPUT);
    CShellWindow* comboTemplate = _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_HC_BTN);
    CShellWindow* buttonTemplate = _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER_PAGE_NEXT_BTN);
    if(!parent || !editTemplate || !comboTemplate || !buttonTemplate) return;
    _shellIconManager.CreateWnd(SQSH_MM_EB7_SETTINGS_PANEL, SQSH_GENERAL_TYPE, parent, eb7SettingsHandler);
    for(int id : {SQSH_MM_EB7_UNIT_CAP_INPUT, SQSH_MM_EB7_BUILD_INPUT, SQSH_MM_EB7_TERRAIN_INPUT}) {
        CShellWindow* wnd = _shellIconManager.CreateWnd(id, SQSH_EDIT_BOX_TYPE, parent, nullptr);
        wnd->Load(editTemplate->m_attr);
    }
    CComboWindow* mapPressure = dynamic_cast<CComboWindow*>(_shellIconManager.CreateWnd(
        SQSH_MM_EB7_MAP_PRESSURE_COMBO, SQSH_COMBO_TYPE, parent, nullptr));
    mapPressure->Load(comboTemplate->m_attr);
    mapPressure->Array.clear();
    mapPressure->Array.emplace_back("Relaxed");
    mapPressure->Array.emplace_back("Standard");
    mapPressure->Array.emplace_back("Tactical");
    mapPressure->Array.emplace_back("Harsh");
    mapPressure->size = mapPressure->Array.size(); mapPressure->pos = 1;
    CComboWindow* survival = dynamic_cast<CComboWindow*>(_shellIconManager.CreateWnd(
        SQSH_MM_EB7_SURVIVAL_COMBO, SQSH_COMBO_TYPE, parent, nullptr));
    survival->Load(comboTemplate->m_attr);
    survival->Array.clear();
    survival->Array.emplace_back("Story");
    survival->Array.emplace_back("Easy");
    survival->Array.emplace_back("Normal");
    survival->Array.emplace_back("Hard");
    survival->Array.emplace_back("Nightmare");
    survival->size = survival->Array.size(); survival->pos = 2;
    CShellPushButton* up = dynamic_cast<CShellPushButton*>(_shellIconManager.CreateWnd(
        SQSH_MM_EB7_SETTINGS_SCROLL_UP, SQSH_PUSH_BUTTON_TYPE, parent, eb7SettingsScrollHandler));
    up->Load(buttonTemplate->m_attr); up->setText("UP");
    CShellPushButton* down = dynamic_cast<CShellPushButton*>(_shellIconManager.CreateWnd(
        SQSH_MM_EB7_SETTINGS_SCROLL_DOWN, SQSH_PUSH_BUTTON_TYPE, parent, eb7SettingsScrollHandler));
    down->Load(buttonTemplate->m_attr); down->setText("DN");
    dynamic_cast<CEditWindow*>(_shellIconManager.GetWnd(SQSH_MM_EB7_UNIT_CAP_INPUT))->SetText("300");
    dynamic_cast<CEditWindow*>(_shellIconManager.GetWnd(SQSH_MM_EB7_BUILD_INPUT))->SetText("2");
    dynamic_cast<CEditWindow*>(_shellIconManager.GetWnd(SQSH_MM_EB7_TERRAIN_INPUT))->SetText("3");
    eb7SettingsCreated = true;
    eb7RefreshSettingsVisibility();
}

static void eb7CommitSettings()
{
    if(!eb7SettingsCreated || !eb7SelectedMap()) return;
    CEditWindow* cap = dynamic_cast<CEditWindow*>(_shellIconManager.GetWnd(SQSH_MM_EB7_UNIT_CAP_INPUT));
    CEditWindow* builders = dynamic_cast<CEditWindow*>(_shellIconManager.GetWnd(SQSH_MM_EB7_BUILD_INPUT));
    CEditWindow* terrain = dynamic_cast<CEditWindow*>(_shellIconManager.GetWnd(SQSH_MM_EB7_TERRAIN_INPUT));
    extended_battle::setUnitCapacity(eb7ParseInt(cap, extended_battle::kUnitCapacityDefault));
    extended_battle::setStartAllocation(eb7ParseInt(builders, 2), eb7ParseInt(terrain, 3));
    CComboWindow* mapPressure = dynamic_cast<CComboWindow*>(_shellIconManager.GetWnd(SQSH_MM_EB7_MAP_PRESSURE_COMBO));
    CComboWindow* survival = dynamic_cast<CComboWindow*>(_shellIconManager.GetWnd(SQSH_MM_EB7_SURVIVAL_COMBO));
    extended_battle::setMapPressure(mapPressure ? mapPressure->pos : 1);
    extended_battle::setSurvivalPressure(survival ? survival->pos : 2);
    cap->SetText(std::to_string(extended_battle::unitCapacity()).c_str());
    builders->SetText(std::to_string(extended_battle::startBuildMasters()).c_str());
    terrain->SetText(std::to_string(extended_battle::startTerrainMasters()).c_str());
}


//battle menu
void loadBattleList() {
	if (battleMaps.empty()) {
        const std::vector<const char*> paths = { "RESOURCE/BATTLE", "RESOURCE/BATTLE/SCENARIO" };
        loadMapVector(battleMaps, paths, ".spg", false);
	}
}

void setMapText() {
    bool survival = true;
    for (int i = 1, s = missionToExec.playersAmountScenarioMax(); i < s; i++) {
        if (battleColors.getPosition(i) != -1) {
            survival = false;
        }
    }

    CTextWindow* textWnd = (CTextWindow*)_shellIconManager.GetWnd(SQSH_MM_BATTLE_MAP_DESCR_TXT);
	std::string text;
    if (survival) {
        text = qdTextDB::instance().getText("Interface.Menu.Messages.Survival");
        text += "\n\n";
        text += getMapName(missionToExec.missionName().c_str());
        text += qdTextDB::instance().getText("Interface.Menu.Messages.SurvivalRecord");
        text += formatTimeWithHour(gameShell->currentSingleProfile.getRecord(missionToExec.missionName()));
    } else {
        text = qdTextDB::instance().getText("Interface.Menu.Messages.Battle");
    }
    textWnd->setText(text);
}

void setSlotClosed(int i, bool closed, bool initSlot = false) {
    int u = i % UI_PLAYERS_MAX;
	CComboWindow* pCombo = (CComboWindow*) _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_SLOT_BTN + u);
	if (closed) {
		pCombo->pos = 0;
	} else if (initSlot) {
		pCombo->pos = 1;
	}
	CColorComboWindow* pColorCombo = (CColorComboWindow*) _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_CLR_BTN + u);
	if (closed) {
		battleColors.disable(i);
	} else if (battleColors.getPosition(i) == -1) {
		pColorCombo->pos = battleColors.enable(i);
	}
}

void setSlotVisible(int i, bool visible) {
	bool slotStateVisible = _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_SLOT_BTN + i)->isVisible();
//	_shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_SLOT_BTN + i)->Show(stateVisible);
	_shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_CLAN_BTN + i)->Show(visible && slotStateVisible);
	_shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_HC_BTN + i)->Show(visible && slotStateVisible);
	_shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_FRM_BTN + i)->Show(visible && slotStateVisible);
	_shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_CLR_BTN + i)->Show(visible && slotStateVisible);
	_shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_CLR_BG + i)->Show(visible && slotStateVisible);
}

void setupFirstSlot(CComboWindow* combo, bool player) {
    const size_t expectedSize = player ? 1 : 6;
    if (combo->Array.size() == expectedSize) return;
    combo->Enable(!player);
    combo->Array.clear();
    if (player) {
        combo->Array.emplace_back(getItemTextFromBase("Player"));
        combo->pos = 0;
    } else {
        combo->Array.emplace_back(getItemTextFromBase("Closed"));
        combo->Array.emplace_back(getItemTextFromBase("AI (Easy)"));
        combo->Array.emplace_back(getItemTextFromBase("AI (Normal)"));
        combo->Array.emplace_back(getItemTextFromBase("AI (Hard)"));
        std::string elite = getItemTextFromBase("AI (Elite)");
        std::string nightmare = getItemTextFromBase("AI (Nightmare)");
        combo->Array.emplace_back(elite.empty() ? "AI (Elite)" : elite);
        combo->Array.emplace_back(nightmare.empty() ? "AI (Nightmare)" : nightmare);
    }
    combo->size = combo->Array.size();

    CComboWindow* clan = dynamic_cast<CComboWindow*>(_shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_CLAN_BTN));
    clan->Enable(!player);
    if (player) clan->pos = 0;
}

///Copies from UI[u] to MD[i]
void copyToMD() {
    for (int u = 0; u < UI_PLAYERS_MAX; ++u) {
        const int i = extended_battle::pageSlotIndex(battlePlayersPage, u);
        if (!extended_battle::isScenarioSlotValid(
                i, missionToExec.playersAmountScenarioMax(), missionToExec.playersData.size())) {
            continue;
        }
        if (battleColors.getPosition(i) == -1) continue;

        CComboWindow* combo = (CComboWindow*) _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_FRM_BTN + u);
        missionToExec.playersData[i].belligerent = SelectableBelligerents[combo->pos];

        combo = (CComboWindow*) _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_SLOT_BTN + u);
        const int aiSlotPosition = combo->pos;
        missionToExec.playersData[i].difficulty = static_cast<Difficulty>(
            extended_battle::difficultyFromAiSlotPosition(aiSlotPosition));

        combo = (CComboWindow*) _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_CLAN_BTN + u);
        missionToExec.playersData[i].clan = combo->pos;

        combo = (CComboWindow*) _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_HC_BTN + u);
        const int economyHandicap = extended_battle::economyHandicapFromComboPosition(combo->pos);
        missionToExec.playersData[i].handicap = (i > 0 && aiSlotPosition >= 4)
            ? extended_battle::profileCodeFromAiSlotPosition(aiSlotPosition)
            : economyHandicap;
    }
}

///Copies from MD[i] to UI[u]
void copyToUI() {
    for (int u = 0; u < UI_PLAYERS_MAX; ++u) {
        const int i = extended_battle::pageSlotIndex(battlePlayersPage, u);
        CComboWindow* slotCombo = (CComboWindow*) _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_SLOT_BTN + u);
        const bool playerValid = extended_battle::isScenarioSlotValid(
            i, missionToExec.playersAmountScenarioMax(), missionToExec.playersData.size());
        slotCombo->Show(playerValid);
        if (!playerValid) {
            slotCombo->pos = 0;
            setSlotVisible(u, false);
            continue;
        }

        if (i == 0) {
            setupFirstSlot(slotCombo, true);
            setSlotVisible(u, true);
        } else {
            setupFirstSlot(slotCombo, false);
            if (battleColors.getPosition(i) != -1) {
                const PlayerData& player = missionToExec.playersData[i];
                slotCombo->pos = extended_battle::aiSlotPositionFromDifficultyAndProfile(
                    static_cast<int>(player.difficulty), player.handicap);
                setSlotVisible(u, true);
            } else {
                slotCombo->pos = 0;
                setSlotVisible(u, false);
            }
        }

        CColorComboWindow* clrCombo = (CColorComboWindow*) _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_CLR_BTN + u);
        clrCombo->pos = battleColors.getPosition(i);

        CComboWindow* combo = (CComboWindow*) _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_FRM_BTN + u);
        combo->pos = getSelectableBelligerentIndex(missionToExec.playersData[i].belligerent);

        combo = (CComboWindow*) _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_CLAN_BTN + u);
        combo->pos = missionToExec.playersData[i].clan;
        if (combo->pos < 0 || combo->pos >= missionToExec.playersAmountScenarioMax()) combo->pos = i;

        combo = (CComboWindow*) _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_HC_BTN + u);
        combo->pos = extended_battle::economyComboPositionFromHandicap(
            extended_battle::economyHandicapPercent(i > 0, missionToExec.playersData[i].handicap));
    }
}

///Updates buttons and page text controls
void updateBattlePageControls() {
    int maxPage = (missionToExec.playersAmountScenarioMax() - 1) / UI_PLAYERS_MAX;
    
    CShellPushButton* prev_btn = ((CShellPushButton*) _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER_PAGE_PREV_BTN));
    prev_btn->Show(0 < battlePlayersPage);
    CShellPushButton* next_btn = ((CShellPushButton*) _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER_PAGE_NEXT_BTN));
    next_btn->Show(battlePlayersPage < maxPage);
    CTextWindow* textWindow = ((CTextWindow*) _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER_PAGE_TXT));
    textWindow->Show(0 < maxPage);
    if (maxPage) {
        std::string pagetext = std::to_string(battlePlayersPage + 1) + " / " + std::to_string(maxPage + 1);
        ((CTextWindow*) _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER_PAGE_TXT))->SetText(pagetext.c_str());
    }
}

///Sets selected map as missionToExec
void setCurrentMission(int pos) {
    //Set page to first and update UI, so we don't go into weird state when changing MD, no need to copy UI to MD
    if (battlePlayersPage != 0) {
        battlePlayersPage = 0;
        copyToUI();
    }
    
    int maxPlayers = 1;
    if (0 <= pos) {
        checkMissionDescription(pos, battleMaps, GT_SINGLE_PLAYER);
        missionToExec = battleMaps[pos];
        maxPlayers = missionToExec.playersAmountScenarioMax();
    }
    battleColors.resize(maxPlayers);
    // Respect the map's declared 1 human + AI defaults instead of silently
    // closing every slot after the first page.
    for (int i = 0; i < maxPlayers; ++i) {
        const RealPlayerType type = missionToExec.playersData[i].realPlayerType;
        const bool declaredActive = type == REAL_PLAYER_TYPE_PLAYER
            || type == REAL_PLAYER_TYPE_AI || type == REAL_PLAYER_TYPE_PLAYER_AI;
        if (declaredActive && battleColors.getPosition(i) == -1) {
            battleColors.enable(i);
        } else if (!declaredActive && i > 0) {
            battleColors.disable(i);
        }
    }
    for (int i = 0; i < UI_PLAYERS_MAX; i++) {
        CComboWindow* slot = dynamic_cast<CComboWindow*>(_shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_SLOT_BTN + i));
        slot->Show(i < maxPlayers);
        bool closed = battleColors.getPosition(i) == -1; //Page is always 0 anyway
        setSlotClosed(i, closed);
        setSlotVisible(i, !closed);

        //Setup clan combo if amount of map doesn't match
        CComboWindow *pCombo = dynamic_cast<CComboWindow*>(_shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_CLAN_BTN + i));
        if (pCombo->size != maxPlayers) {
            pCombo->Array.clear();
            std::string clan = getItemTextFromBase("Clan");
            for (int pi = 0; pi < maxPlayers; pi++) {
                pCombo->Array.emplace_back(clan + std::to_string(pi + 1));
            }
            pCombo->size = pCombo->Array.size();
            pCombo->pos = i;
        }
    }

    updateBattlePageControls();
    _shellIconManager.GetWnd(SQSH_MM_BATTLE_GO_BTN)->Enable(pos != -1);
    setMapText();
    eb7RefreshSettingsVisibility();
}

void setupBattleDescWnd(int index, std::vector<MissionDescription>& mVect, int mapWndID, int mapDescrWndID) {
	checkMissionDescription(index, mVect, GT_SINGLE_PLAYER);
	((CShowMapWindow*)_shellIconManager.GetWnd(mapWndID))->setWorldID( mVect[index].worldID() );
    setMapText();
}

void onBattleMenuOpening() {
	StartSpace();
    eb7CreateSettingsControls();
	CListBoxWindow* list = (CListBoxWindow*)_shellIconManager.GetWnd(SQSH_MM_MAP_LIST);
	list->NewItem(1);
	list->Clear();
    for (int i = 0; i < battleMaps.size(); i++) {
		std::string name = getMapName(battleMaps[i].missionName().c_str());
		list->AddString(name, 0);
	}
    
    battleColors.reset(UI_PLAYERS_MAX, playerAllowedColorSize);
    battleColors.enable(0);
    CComboWindow* slot1 = (CComboWindow*) _shellIconManager.GetWnd(SQSH_MM_BATTLE_PLAYER1_SLOT_BTN);
    setupFirstSlot(slot1, true);
    setSlotClosed(1, false, true);
    setSlotClosed(2, true);
    setSlotClosed(3, true);

    if (battleMaps.empty()) {
        list->SetCurSel(-1);
        clearMapDescWnd(SQSH_MM_BATTLE_MAP, SQSH_MM_BATTLE_MAP_DESCR_TXT, -1);
    } else {
        list->SetCurSel(0);
        setupBattleDescWnd(0, battleMaps, SQSH_MM_BATTLE_MAP, SQSH_MM_BATTLE_MAP_DESCR_TXT);
    }

    integrations::set_rich_presence(RichPresenceActivityBattle);
    flagNeedRefresh = true;
}

std::string getSurvivalFileName(const std::string& fileName) {
    //Will return empty string if file wasn't indexed
    std::string path = convert_path_content("Resource/BATTLE/SURVIVAL/" + fileName + ".spg");
    bool exists = !path.empty() && std::filesystem::exists(std::filesystem::u8path(path));
    if (exists) {
        return path;
    } else {
        fprintf(stderr, "Survival file not found for current map at: %s\n", path.c_str());
        return "";
    }
}

void startBattle(int pos, CShellWindow* pWnd) {
    eb7CommitSettings();
	int i;
	for (i = 1; i < missionToExec.playersAmountScenarioMax(); i++) {
		if (battleColors.getPosition(i) != -1) {
			break;
		}
	}
	bool survival = false;
	if (i == missionToExec.playersAmountScenarioMax()) {
        //All slots are closed
		std::string surv = getSurvivalFileName(battleMaps[pos].missionName());
		if (!surv.empty()) {
            survival = true;
			missionToExec = MissionDescription(surv.c_str());
		}
	}

    if (const Profile* profile = gameShell->currentSingleProfile.getCurrentProfile()) {
        auto player = missionToExec.getActivePlayerData();
        if (player) player->setName(profile->name);
    }
    
    //Write current page UI settings into MD
    copyToMD();
    
    //Setup all player slots
	for (i = 0; i < missionToExec.playersAmountScenarioMax(); i++) {
        if (battleColors.getPosition(i) != -1) {
            missionToExec.playersData[i].colorIndex = battleColors.getPosition(i);
            missionToExec.playersData[i].realPlayerType = i ? REAL_PLAYER_TYPE_AI : REAL_PLAYER_TYPE_PLAYER;
        } else {
            missionToExec.playersData[i].realPlayerType = REAL_PLAYER_TYPE_CLOSE;
        }
	}

	missionToExec.shufflePlayers();

	gameShell->currentSingleProfile.setLastGameType(survival ? UserSingleProfile::SURVIVAL : UserSingleProfile::BATTLE);

	gb_Music.FadeVolume(_fEffectButtonTotalTime*0.001f);
	_shellIconManager.SwitchMenuScreens(pWnd->m_pParent->ID, SQSH_MM_LOADING_MISSION_SCR);
}

void onMMMapList(CShellWindow* pWnd, InterfaceEventCode code, int param) {
	if ( code == EVENT_PRESSED && intfCanHandleInput() ) {
		CListBoxWindow* list = (CListBoxWindow*)_shellIconManager.GetWnd(SQSH_MM_MAP_LIST);
		int pos = list->GetCurSel();
		if (0 <= pos && pos < battleMaps.size()) {
            setCurrentMission(pos);
			((CShowMapWindow*)_shellIconManager.GetWnd(SQSH_MM_BATTLE_MAP))->setWorldID( missionToExec.worldID() );
            setMapText();
		}
	} else if ( code == EVENT_DOUBLECLICK && intfCanHandleInput() ) {
		int pos = ((CListBoxWindow*)_shellIconManager.GetWnd(SQSH_MM_MAP_LIST))->GetCurSel();
        if (0 <= pos && pos < battleMaps.size()) {
            setCurrentMission(pos);
			startBattle(pos, pWnd);
		}
	}
}

void onMMBattleGoButton(CShellWindow* pWnd, InterfaceEventCode code, int param) {
	if( code == EVENT_UNPRESSED && intfCanHandleInput() ) {
		int pos = ((CListBoxWindow*)_shellIconManager.GetWnd(SQSH_MM_MAP_LIST))->GetCurSel();
		startBattle(pos, pWnd);
	}		
}

void onMMBattleFrmButton(CShellWindow* pWnd, InterfaceEventCode code, int param) {
    setupFrameButton(pWnd, code, pWnd->ID - SQSH_MM_BATTLE_PLAYER1_FRM_BTN, false);
}

void onMMBattleClrButton(CShellWindow* pWnd, InterfaceEventCode code, int param) {
    const int i = extended_battle::pageSlotIndex(battlePlayersPage, pWnd->ID - SQSH_MM_BATTLE_PLAYER1_CLR_BTN);
    if (!extended_battle::isScenarioSlotValid(i, missionToExec.playersAmountScenarioMax(), missionToExec.playersData.size())) return;
	CColorComboWindow *pCombo = (CColorComboWindow*) pWnd;
	if( code == EVENT_CREATEWND ) {
		pCombo->pos = i; //0 to 3
	} else if ( code == EVENT_UNPRESSED && intfCanHandleInput() ) {
		pCombo->pos = battleColors.putNext(i);
	} else if ( code == EVENT_RUNPRESSED && intfCanHandleInput() ) {
		pCombo->pos = battleColors.putPrevious(i);
	}
}

void onMMBattleFirstSlotButton(CShellWindow* pWnd, InterfaceEventCode code, int param) {
	if ( code == EVENT_DRAWWND ) {
        //Workaround as doing this before menu switch doesn't work
        if (flagNeedRefresh) {
            flagNeedRefresh = false;
            int pos = ((CListBoxWindow*) _shellIconManager.GetWnd(SQSH_MM_MAP_LIST))->GetCurSel();
            setCurrentMission(pos);
        }
    } else if ( (code == EVENT_UNPRESSED || code == EVENT_RUNPRESSED) && intfCanHandleInput() ) {
        if (battlePlayersPage != 0) {
            const int i = extended_battle::pageSlotIndex(battlePlayersPage, 0);
            if (!extended_battle::isScenarioSlotValid(i, missionToExec.playersAmountScenarioMax(), missionToExec.playersData.size())) return;
            CComboWindow *pCombo = (CComboWindow*) pWnd;
            setSlotClosed(i, pCombo->pos == 0);
            setSlotVisible(0, battleColors.getPosition(i) != -1);
            setMapText();
        }
	}
}

void onMMBattleSlotButton(CShellWindow* pWnd, InterfaceEventCode code, int param) {
	CComboWindow *pCombo = (CComboWindow*) pWnd;
	if( code == EVENT_CREATEWND ) {
		pCombo->Array.emplace_back( getItemTextFromBase("Closed") );
		pCombo->Array.emplace_back( getItemTextFromBase("AI (Easy)") );
		pCombo->Array.emplace_back( getItemTextFromBase("AI (Normal)") );
        pCombo->Array.emplace_back( getItemTextFromBase("AI (Hard)") );
        std::string elite = getItemTextFromBase("AI (Elite)");
        std::string nightmare = getItemTextFromBase("AI (Nightmare)");
        pCombo->Array.emplace_back(elite.empty() ? "AI (Elite)" : elite);
        pCombo->Array.emplace_back(nightmare.empty() ? "AI (Nightmare)" : nightmare);
		pCombo->size = pCombo->Array.size();
		pCombo->pos = 0;
	} else if ( (code == EVENT_UNPRESSED || code == EVENT_RUNPRESSED) && intfCanHandleInput() ) {
        int u = UI_PLAYERS_MAX - 1 - (SQSH_MM_BATTLE_PLAYER4_SLOT_BTN - pWnd->ID);
        const int i = extended_battle::pageSlotIndex(battlePlayersPage, u);
        if (!extended_battle::isScenarioSlotValid(i, missionToExec.playersAmountScenarioMax(), missionToExec.playersData.size())) return;
        setSlotClosed(i, pCombo->pos == 0);
        setSlotVisible(u, battleColors.getPosition(i) != -1);
        setMapText();
	}
}

void onMMBattleClanButton(CShellWindow* pWnd, InterfaceEventCode code, int param) {
	if( code == EVENT_CREATEWND ) {
		CComboWindow *pCombo = (CComboWindow*) pWnd;
        std::string clan = getItemTextFromBase("Clan");
        pCombo->Array.clear();
        pCombo->Array.push_back(clan + "1");
		pCombo->size = pCombo->Array.size();
		pCombo->pos = 0;
	}
}

void onMMBattleHCButton(CShellWindow* pWnd, InterfaceEventCode code, int param) {
	if( code == EVENT_CREATEWND ) {
		CComboWindow *pCombo = (CComboWindow*) pWnd;
		pCombo->Array.emplace_back("100%" );
		pCombo->Array.emplace_back("70%" );
		pCombo->Array.emplace_back("50%" );
		pCombo->Array.emplace_back("30%" );
		pCombo->size = 4;
		pCombo->pos = 0;
	}
}

void setBattlePage(bool direction) {
    if (direction) {
        int maxPage = (missionToExec.playersAmountScenarioMax() - 1) / UI_PLAYERS_MAX;
        if (0 < maxPage && battlePlayersPage < maxPage) {
            copyToMD();
            battlePlayersPage = std::min(battlePlayersPage + 1, maxPage);
            copyToUI();
            updateBattlePageControls();
        }
    } else {
        if (0 < battlePlayersPage) {
            copyToMD();
            battlePlayersPage--;
            copyToUI();
            updateBattlePageControls();
        }
    }
}

void onMMBattlePageNextButton(CShellWindow* pWnd, InterfaceEventCode code, int param) {
    if ((code == EVENT_UNPRESSED || code == EVENT_RUNPRESSED) && intfCanHandleInput()) {
        setBattlePage(true);
    }
}

void onMMBattlePagePrevButton(CShellWindow* pWnd, InterfaceEventCode code, int param) {
    if ((code == EVENT_UNPRESSED || code == EVENT_RUNPRESSED) && intfCanHandleInput()) {
        setBattlePage(false);
    }
}

void onMMBattlePageText(CShellWindow* pWnd, InterfaceEventCode code, int param) {
    if (code == EVENT_UNPRESSED && intfCanHandleInput()) {
        setBattlePage(true);
    } else if (code == EVENT_RUNPRESSED && intfCanHandleInput()) {
        setBattlePage(false);
    }
}

//////////////////////

