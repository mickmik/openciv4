#include "Interface.h"

#include "CvGameCoreDLL.h"
#include "CvCity.h"
#include "CvDLLButtonPopup.h"
#include "CvDLLWidgetData.h"
#include "CvMap.h"
#include "CvMessageControl.h"
#include "CvPlayerAI.h"
#include "CvPlot.h"
#include "CvPopupInfo.h"
#include "CvDiploParameters.h"
#include "CvPopupReturn.h"
#include "CvSelectionGroup.h"
#include "CvTalkingHeadMessage.h"
#include "CvUnit.h"
#include "Net.h"

#include "render/MapSnapshot.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <set>

#include <pybind11/pybind11.h>
namespace py = pybind11;

namespace oc4::host
{
	namespace
	{
		CvUnit* unitOf(const IDInfo& info)
		{
			if (info.eOwner < 0 || info.eOwner >= GC.getMAX_PLAYERS())
				return nullptr;
			return CvPlayerAI::getPlayerNonInl(info.eOwner).getUnit(info.iID);
		}

		// A 4 by 4 block of BGRA8 pixels as DXT1: the far corners of the colours' box as its two
		// colours (four-colour mode), each pixel the nearest of the four.
		void encodeBc1(const uint32_t px[16], unsigned char out[8])
		{
			int lo[3] = { 255, 255, 255 }, hi[3] = { 0, 0, 0 };
			for (int i = 0; i < 16; ++i)
				for (int c = 0; c < 3; ++c)
				{
					const int v = int((px[i] >> (8 * c)) & 255);
					lo[c] = std::min(lo[c], v), hi[c] = std::max(hi[c], v);
				}
			const auto to565 = [](const int bgr[3]) { return uint16_t(((bgr[2] >> 3) << 11) | ((bgr[1] >> 2) << 5) | (bgr[0] >> 3)); };
			uint16_t c0 = to565(hi), c1 = to565(lo);
			if (c0 < c1)
				std::swap(c0, c1);
			const auto expand = [](uint16_t c, int out[3]) {
				out[0] = (c & 31) * 255 / 31, out[1] = ((c >> 5) & 63) * 255 / 63, out[2] = (c >> 11) * 255 / 31;
			};
			int pal[4][3];
			expand(c0, pal[0]);
			expand(c1, pal[1]);
			for (int c = 0; c < 3; ++c)
				pal[2][c] = (2 * pal[0][c] + pal[1][c]) / 3, pal[3][c] = (pal[0][c] + 2 * pal[1][c]) / 3;
			uint32_t bits = 0;
			if (c0 != c1) // (equal, it is three-colour mode: every pixel the first)
				for (int i = 0; i < 16; ++i)
				{
					int best = 0, bestDistance = INT_MAX;
					for (int k = 0; k < 4; ++k)
					{
						int d = 0;
						for (int c = 0; c < 3; ++c)
						{
							const int e = int((px[i] >> (8 * c)) & 255) - pal[k][c];
							d += e * e;
						}
						if (d < bestDistance)
							best = k, bestDistance = d;
					}
					bits |= uint32_t(best) << (2 * i);
				}
			out[0] = uint8_t(c0), out[1] = uint8_t(c0 >> 8), out[2] = uint8_t(c1), out[3] = uint8_t(c1 >> 8);
			for (int i = 0; i < 4; ++i)
				out[4 + i] = uint8_t(bits >> (8 * i));
		}
	}

	unsigned char* Interface::getMinimapBaseTexture() const
	{
		const int size = std::max(GC.getDefineINT("MINIMAP_RENDER_SIZE"), 4) & ~3;
		m_minimapBase.assign(size_t(size) * size_t(size) / 2, 0);
		CvMap& map = GC.getMap();
		const int w = map.getGridWidth(), h = map.getGridHeight();
		if (w <= 0 || h <= 0)
			return m_minimapBase.data();
		// Each plot's colour, as the window's minimap has it without owners or fog.
		std::vector<uint32_t> plots(size_t(w) * size_t(h), 0xFF000000);
		for (int i = 0; i < map.numPlots(); ++i)
		{
			const CvPlot* plot = map.plotByIndex(i);
			if (!plot || plot->getX() < 0 || plot->getY() < 0 || plot->getX() >= w || plot->getY() >= h)
				continue;
			const int t = plot->getTerrainType();
			uint32_t c = t >= 0 && size_t(t) < minimapTerrainColors.size() ? minimapTerrainColors[size_t(t)] : plot->isWater() ? 0xFF8C5A28 : 0xFF808080;
			if (plot->isPeak())
				c = 0xFFBFBFBF;
			else if (plot->isHills())
				c = 0xFF000000 | (((c >> 16 & 255) * 4 / 5) << 16) | (((c >> 8 & 255) * 4 / 5) << 8) | ((c & 255) * 4 / 5);
			plots[size_t(plot->getX()) + size_t(plot->getY()) * size_t(w)] = c;
		}
		// The texture's rows from the north, in blocks of four by four.
		const int blocks = size / 4;
		for (int by = 0; by < blocks; ++by)
			for (int bx = 0; bx < blocks; ++bx)
			{
				uint32_t px[16];
				for (int j = 0; j < 4; ++j)
					for (int i = 0; i < 4; ++i)
					{
						const int x = (bx * 4 + i) * w / size, y = h - 1 - (by * 4 + j) * h / size;
						px[j * 4 + i] = plots[size_t(x) + size_t(y) * size_t(w)];
					}
				encodeBc1(px, &m_minimapBase[(size_t(by) * size_t(blocks) + size_t(bx)) * 8]);
			}
		return m_minimapBase.data();
	}

	void Interface::setDiploQueue(CvDiploParameters* pDiploParams, PlayerTypes ePlayer)
	{
		// (the active player's own contact: at once; another's waits in the player's queue)
		if (pDiploParams && ePlayer != NO_PLAYER && diplomacyAsked && ePlayer == GC.getGame().getActivePlayer())
			diplomacyAsked(pDiploParams, ePlayer);
		else if (pDiploParams && ePlayer != NO_PLAYER && ePlayer != GC.getGame().getActivePlayer() && GC.getGame().isNetworkMultiPlayer())
			delete pDiploParams; // (over the network: on that player's machine, as Diplomacy::begin)
		else if (pDiploParams && ePlayer != NO_PLAYER)
			CvPlayerAI::getPlayerNonInl(ePlayer).addDiplomacy(pDiploParams);
	}

	bool Interface::selected(const CvUnit* pUnit) const
	{
		for (CLLNode<IDInfo>* n = m_selection.head(); n; n = m_selection.next(n))
			if (n->m_data.eOwner == pUnit->getOwner() && n->m_data.iID == pUnit->getID())
				return true;
		return false;
	}

	CvUnit* Interface::getHeadSelectedUnit()
	{
		// Units that died since are dropped on the way.
		while (CLLNode<IDInfo>* n = m_selection.head())
		{
			if (CvUnit* u = unitOf(n->m_data))
				return u;
			m_selection.deleteNode(n);
		}
		return nullptr;
	}

	CvUnit* Interface::getSelectionUnit(int iIndex)
	{
		int i = 0;
		for (CLLNode<IDInfo>* n = m_selection.head(); n; n = m_selection.next(n), ++i)
			if (i == iIndex)
				return unitOf(n->m_data);
		return nullptr;
	}

	CvPlot* Interface::getSelectionPlot()
	{
		CvUnit* head = getHeadSelectedUnit();
		return head ? head->plot() : nullptr;
	}

	bool Interface::soundPlace(const NiPoint3& point, std::optional<Sounds::Place>& place)
	{
		place.reset();
		if (point.x == -1.0f && point.y == -1.0f)
			return true; // (no place)
		CvMap& map = GC.getMap();
		const float width = float(map.getGridWidth()) * float(GC.getPLOT_SIZE()), height = float(map.getGridHeight()) * float(GC.getPLOT_SIZE());
		if (map.getGridWidth() <= 0 || map.getGridHeight() <= 0 || width <= 0 || height <= 0)
			return true;
		// (CvMap::plotXToPointX: the plot's middle, the landscape centred on 0)
		const Sounds::Place p{ (point.x + width / 2) * float(map.getGridWidth()) / width, (point.y + height / 2) * float(map.getGridHeight()) / height };
		if (const CvPlot* plot = map.plot(int(std::floor(p.x)), int(std::floor(p.y))))
			if (const TeamTypes team = GC.getGame().getActiveTeam(); team != NO_TEAM && !plot->isVisible(team, false))
				return false;
		place = p;
		return true;
	}

	void Interface::playGeneralSound(LPCTSTR pszSound, NiPoint3 vPos)
	{
		std::optional<Sounds::Place> place;
		if (sounds && pszSound && *pszSound && soundPlace(vPos, place))
			sounds->play(pszSound, place);
	}

	void Interface::playGeneralSound(int iSoundId, int iSoundType, NiPoint3 vPos)
	{
		std::optional<Sounds::Place> place;
		if (sounds && soundPlace(vPos, place))
			sounds->play(iSoundType == AUDIOTAG_3DSCRIPT ? AudioScripts::Script3D : AudioScripts::Script2D, iSoundId, place);
	}

	namespace
	{
		// What a message points at, if it does: its icon over its plot, or, that out of the view, at
		// the view's edge towards it (either of its arrows asked for).
		Interface::Alert alertOf(const char* icon, ColorTypes color, int x, int y, bool offScreen, bool onScreen)
		{
			if (!icon || !*icon || (!offScreen && !onScreen) || !GC.getMap().plot(x, y))
				return {};
			return { x, y, icon, color };
		}
	}

	// A message to a player, as the original engine takes it: into the player's messages (the
	// turn log, saved with the game; not one only to be shown), and for the active player on
	// the screen for its length in seconds (EVENT_MESSAGE_TIME if none), its sound played.
	void Interface::addMessage(PlayerTypes ePlayer, bool /*bForce*/, int iLength, CvWString szString, LPCTSTR pszSound,
		InterfaceMessageTypes eType, LPCSTR pszIcon, ColorTypes eFlashColor, int iFlashX, int iFlashY, bool bShowOffScreenArrows,
		bool bShowOnScreenArrows)
	{
		if (ePlayer < 0 || ePlayer >= GC.getMAX_PLAYERS())
			return;
		if (eType != MESSAGE_TYPE_DISPLAY_ONLY)
			CvPlayerAI::getPlayerNonInl(ePlayer).addMessage(CvTalkingHeadMessage(GC.getGame().getGameTurn(), iLength, szString.c_str(), pszSound, eType,
				pszIcon, eFlashColor, iFlashX, iFlashY, bShowOffScreenArrows, bShowOnScreenArrows));
		if (ePlayer != GC.getGame().getActivePlayer())
			return;
		const Alert alert = alertOf(pszIcon, eFlashColor, iFlashX, iFlashY, bShowOffScreenArrows, bShowOnScreenArrows);
		// (of a stack attack's battle, played after the fact: told when it has played)
		if (const uint64_t after = Entities::lastReplay())
		{
			std::lock_guard lock(m_shownMutex);
			m_held.push_back({ after, szString.c_str(), iLength, pszSound ? pszSound : "", alert });
			return;
		}
		show(szString.c_str(), iLength, alert);
		if (sounds && pszSound && *pszSound)
			sounds->play(pszSound);
	}

	void Interface::releaseHeldMessages()
	{
		std::vector<Held> due;
		{
			std::lock_guard lock(m_shownMutex);
			while (!m_held.empty() && Entities::replaysOver(m_held.front().after))
			{
				due.push_back(std::move(m_held.front()));
				m_held.pop_front();
			}
		}
		for (const Held& h : due)
		{
			show(h.text, h.seconds, h.alert);
			if (sounds && !h.sound.empty())
				sounds->play(h.sound.c_str());
		}
	}

	void Interface::doPing(int iX, int iY, PlayerTypes ePlayer)
	{
		const CvPlot* plot = GC.getMap().plot(iX, iY);
		if (!plot)
			return;
		if (std::getenv("OC4_PLAY_LOG"))
			std::printf("  ping: player %d at %d,%d\n", int(ePlayer), iX, iY);
		if (const int effect = GC.getInfoTypeForString("EFFECT_PING", true); effect >= 0)
			gDLL->getEngineIFace()->TriggerEffect(effect, plot->getPoint(), 0);
		if (sounds)
			sounds->play("AS2D_PING");
	}

	void Interface::addCombatMessage(PlayerTypes ePlayer, CvWString szString)
	{
		if (ePlayer >= 0 && ePlayer < GC.getMAX_PLAYERS())
			CvPlayerAI::getPlayerNonInl(ePlayer).addMessage(CvTalkingHeadMessage(GC.getGame().getGameTurn(), GC.getEVENT_MESSAGE_TIME(), szString.c_str(),
				nullptr, MESSAGE_TYPE_COMBAT_MESSAGE));
	}

	void Interface::addQuestMessage(PlayerTypes ePlayer, CvWString szString, int /*iQuestId*/)
	{
		if (ePlayer >= 0 && ePlayer < GC.getMAX_PLAYERS())
			CvPlayerAI::getPlayerNonInl(ePlayer).addMessage(CvTalkingHeadMessage(GC.getGame().getGameTurn(), GC.getEVENT_MESSAGE_TIME(), szString.c_str(),
				nullptr, MESSAGE_TYPE_QUEST));
	}

	// (the messages of the last turn again, when a game is loaded: CvPlayer::showMissedMessages)
	void Interface::showMessage(CvTalkingHeadMessage& msg)
	{
		show(msg.getDescription(), msg.getLength(), alertOf(msg.getIcon(), msg.getFlashColor(), msg.getX(), msg.getY(), msg.getOffScreenArrows(), msg.getOnScreenArrows()));
	}

	void Interface::clearEventMessages()
	{
		std::lock_guard lock(m_shownMutex);
		m_shown.clear();
		m_held.clear();
		m_alerts.clear();
	}

	void Interface::show(const std::wstring& text, int seconds, const Alert& alert)
	{
		if (text.empty())
			return;
		if (seconds <= 0)
			seconds = GC.getEVENT_MESSAGE_TIME();
		std::lock_guard lock(m_shownMutex);
		const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(std::max(seconds, 1));
		if (alert.x >= 0)
		{
			std::erase_if(m_alerts, [&](const Pointed& p) { return p.until <= std::chrono::steady_clock::now() || (p.alert.x == alert.x && p.alert.y == alert.y); });
			m_alerts.push_back({ alert, until });
			while (m_alerts.size() > 12) // (as the lines: the oldest go first)
				m_alerts.pop_front();
		}
		// (the same one again while it is up, as a mod's weather has it plot after plot: one line,
		// counted, moved to the newest)
		int count = 1;
		if (const auto same = std::ranges::find(m_shown, text, &Shown::text); same != m_shown.end())
		{
			count = same->count + 1;
			m_shown.erase(same);
		}
		m_shown.push_back({ text, until, count });
		while (m_shown.size() > 12) // (the oldest go first when many come at once)
			m_shown.pop_front();
	}

	std::vector<Interface::ShownMessage> Interface::shownMessages() const
	{
		const auto now = std::chrono::steady_clock::now();
		std::lock_guard lock(m_shownMutex);
		std::vector<ShownMessage> out;
		for (const Shown& s : m_shown)
			if (const float left = std::chrono::duration<float>(s.until - now).count(); left > 0)
				out.push_back({ s.count > 1 ? s.text + L" (x" + std::to_wstring(s.count) + L")" : s.text, std::min(1.0f, left) }); // (the last second fades it)
		return out;
	}

	std::vector<Interface::Alert> Interface::alerts() const
	{
		const auto now = std::chrono::steady_clock::now();
		std::lock_guard lock(m_shownMutex);
		std::vector<Alert> out;
		for (const Pointed& p : m_alerts)
			if (const float left = std::chrono::duration<float>(p.until - now).count(); left > 0)
				out.emplace_back(p.alert).alpha = std::min(1.0f, left);
		return out;
	}

	// A unit of the active player picked, or sent somewhere: its sound for it (the art's, else
	// its people's voice, as CvSelectionGroup::playActionSound picks an order's), where it is.
	void Interface::unitSound(const CvUnit* pUnit, bool order)
	{
		if (!sounds || !pUnit || pUnit->getOwner() != GC.getGame().getActivePlayer())
			return;
		const CvPlayer& owner = CvPlayerAI::getPlayerNonInl(pUnit->getOwner());
		const CvArtInfoUnit* art = pUnit->getArtInfo(0, owner.getCurrentEra());
		int script = art ? (order ? art->getActionSoundScriptId() : art->getSelectionSoundScriptId()) : -1;
		if (script < 0 && owner.getCivilizationType() != NO_CIVILIZATION)
		{
			const CvCivilizationInfo& civ = GC.getCivilizationInfo(owner.getCivilizationType());
			script = order ? civ.getActionSoundScriptId() : civ.getSelectionSoundScriptId();
		}
		sounds->play(AudioScripts::Script3D, script, Sounds::Place{ float(pUnit->getX()) + 0.5f, float(pUnit->getY()) + 0.5f });
	}

	void Interface::insertIntoSelectionList(CvUnit* pUnit, bool bClear, bool bToggle, bool bGroup, bool bSound, bool /*bMinimalChange*/)
	{
		if (bSound && (bClear || m_selection.getLength() == 0)) // (once for a group, inserted unit by unit)
			unitSound(pUnit, false);
		bool changed = bClear && m_selection.getLength() > 0;
		if (bClear)
			m_selection.clear();
		if (!pUnit)
		{
			if (changed)
				leaveInterfaceMode();
			return;
		}
		const auto insert = [&](CvUnit* u) {
			if (!selected(u))
			{
				m_selection.insertAtEnd(u->getIDInfo());
				changed = true;
			}
			else if (bToggle)
				removeFromSelectionList(u);
		};
		if (bGroup && pUnit->getGroup())
		{
			CvSelectionGroup* group = pUnit->getGroup();
			for (CLLNode<IDInfo>* n = group->headUnitNode(); n; n = group->nextUnitNode(n))
				if (CvUnit* u = unitOf(n->m_data))
					insert(u);
		}
		else
			insert(pUnit);
		m_lastSelected = pUnit;
		selectionChanged();
		if (changed)
			leaveInterfaceMode();
	}

	// The game decides: a unit of another group brings its whole group, alt and ctrl the units on the plot that can still move.
	void Interface::selectUnit(CvUnit* pUnit, bool bClear, bool bToggle, bool bSound)
	{
		if (pUnit)
			GC.getGame().selectUnit(pUnit, bClear, bToggle, bSound);
	}

	void Interface::selectGroup(CvUnit* pUnit, bool bShift, bool bCtrl, bool bAlt)
	{
		if (pUnit)
			GC.getGame().selectGroup(pUnit, bShift, bCtrl, bAlt);
	}

	void Interface::selectAll(CvPlot* pPlot)
	{
		if (m_selection.getLength() > 0)
			leaveInterfaceMode();
		m_selection.clear();
		for (int i = 0; pPlot && i < pPlot->getNumUnits(); ++i)
			if (CvUnit* u = pPlot->getUnitByIndex(i); u && u->getOwner() == GC.getGame().getActivePlayer())
				insertIntoSelectionList(u, false, false, false, false, false);
	}

	bool Interface::removeFromSelectionList(CvUnit* pUnit)
	{
		for (CLLNode<IDInfo>* n = m_selection.head(); n; n = m_selection.next(n))
			if (n->m_data.eOwner == pUnit->getOwner() && n->m_data.iID == pUnit->getID())
			{
				m_selection.deleteNode(n);
				selectionChanged();
				leaveInterfaceMode();
				return true;
			}
		return false;
	}

	// Whether the selected units are exactly the head unit's group (no need to join them).
	bool Interface::mirrorsSelectionGroup()
	{
		CvUnit* head = getHeadSelectedUnit();
		CvSelectionGroup* group = head ? head->getGroup() : nullptr;
		if (!group || group->getNumUnits() != m_selection.getLength())
			return false;
		for (CLLNode<IDInfo>* n = group->headUnitNode(); n; n = group->nextUnitNode(n))
			if (CvUnit* u = unitOf(n->m_data); !u || !selected(u))
				return false;
		return true;
	}

	CvSelectionGroup* Interface::getSelectionList()
	{
		CvUnit* head = getHeadSelectedUnit();
		return head ? head->getGroup() : nullptr;
	}

	bool Interface::canSelectionListFound()
	{
		CvUnit* head = getHeadSelectedUnit();
		return head && head->getGroup() && head->getGroup()->canStartMission(MISSION_FOUND, -1, -1, head->plot(), true);
	}

	void Entities::createUnitEntity(CvUnit* pUnit)
	{
		pUnit->setEntity(reinterpret_cast<CvEntity*>(pUnit));
	}

	bool Entities::IsSelected(const CvEntity* pEntity) const
	{
		return pEntity && m_selection.isSelected(reinterpret_cast<const CvUnit*>(pEntity));
	}

	std::unordered_map<const void*, MissionTypes> Entities::s_missions;

	namespace
	{
		std::mutex g_movementMutex;
		std::unordered_map<uint64_t, Entities::Movement> g_movements;

		uint64_t movementKey(const IDInfo& unit)
		{
			return uint64_t(uint32_t(unit.eOwner)) << 32 | uint32_t(unit.iID);
		}
	}

	namespace
	{
		void forgetDamage(const CvUnit* unit); // (below, with the battles)
	}

	void Entities::destroyEntity(CvEntity*& pEntity, bool)
	{
		s_missions.erase(pEntity);
		forgetDamage(reinterpret_cast<const CvUnit*>(pEntity));
		{
			std::lock_guard lock(g_movementMutex);
			if (const auto* unit = reinterpret_cast<const CvUnit*>(pEntity))
				g_movements.erase(movementKey(unit->getIDInfo()));
		}
		pEntity = nullptr;
	}

	namespace
	{
		// Whether a unit told its new plot was brought there by a ship: the DLL moves the ship, then
		// its cargo, and tells the ship's new plot last, so a ship there whose new plot is not told
		// yet is the one that brings it. (A ship never told its plot, in a game just loaded, brings
		// its cargo too; g_movementMutex is held.)
		bool broughtByShip(const CvUnit& unit)
		{
			const CvPlot* plot = unit.plot();
			if (!plot || unit.getDomainType() == DOMAIN_SEA)
				return false;
			// (cargo: hidden from the others for that alone, CvUnit::isInvisible; a spy, hidden
			// anyway, by being on the water)
			const TeamTypes others = CvPlayerAI::getPlayerNonInl(PlayerTypes(GC.getBARBARIAN_PLAYER())).getTeam();
			const bool cargo = unit.isInvisible(others, false, true) && (!unit.isInvisible(others, false, false) || plot->isWater());
			const std::pair at{ unit.getX(), unit.getY() };
			for (int i = 0; i < plot->getNumUnits(); ++i)
				if (const CvUnit* ship = plot->getUnitByIndex(i); ship && ship->getDomainType() == DOMAIN_SEA && ship->getTeam() == unit.getTeam())
				{
					const auto it = g_movements.find(movementKey(ship->getIDInfo()));
					const bool told = it != g_movements.end() && !it->second.plots.empty();
					if (told ? it->second.plots.back() != at : cargo)
						return true;
				}
			return false;
		}
	}

	void Entities::updateEnemyGlow(CvUnitEntity* pEntity)
	{
		// (CvUnit::setXY's, once the unit is on its new plot; the game's and the player's own,
		// for every unit when a war starts or ends: no new plot then)
		const auto* unit = reinterpret_cast<const CvUnit*>(pEntity);
		if (!unit || unit->getOwner() < 0 || unit->getID() < 0 || unit->getX() < 0)
			return;
		const std::pair at{ unit->getX(), unit->getY() };
		std::lock_guard lock(g_movementMutex);
		Movement& m = g_movements[movementKey(unit->getIDInfo())];
		if (m.unit.eOwner < 0)
			m.unit = unit->getIDInfo();
		// (one in a stack no snapshot shows keeps its walks: those of a turn before, gone with its
		// stack, are not walked again when it leaves it)
		const int turn = GC.getGame().getGameTurn();
		if (m.turn != turn && m.plots.size() > 1)
			m.plots.erase(m.plots.begin(), m.plots.end() - 1);
		m.turn = turn;
		if (m.plots.empty() || m.plots.back() != at)
		{
			if (broughtByShip(*unit))
				m.plots.clear(), m.carried = true;
			m.plots.push_back(at);
		}
		// (only the last few: a unit no snapshot shows, in a stack or out of sight, keeps no more)
		if (m.plots.size() > 32)
			m.plots.erase(m.plots.begin(), m.plots.end() - 32);
	}

	void Entities::ExecuteMove(CvUnitEntity* pEntity, float, bool bCombat)
	{
		// CvSelectionGroup::groupMove's, once the group's moves this update are done: the original
		// engine walks the plots queued since in a second (the DLL asks for MISSION_MOVE_TO's 4
		// turn slices), half that for a human player's units with Quick Moves (Wine film,
		// testgames/shots/walk).
		const auto* unit = reinterpret_cast<const CvUnit*>(pEntity);
		if (!unit || bCombat || unit->getOwner() < 0)
			return;
		const CvPlayer& owner = CvPlayerAI::getPlayerNonInl(unit->getOwner()); // (exported: GET_PLAYER inlines a static the Windows DLL does not export)
		const float seconds = owner.isHuman() && owner.isOption(PLAYEROPTION_QUICK_MOVES) ? 0.5f : 1.0f;
		std::lock_guard lock(g_movementMutex);
		if (const auto it = g_movements.find(movementKey(unit->getIDInfo())); it != g_movements.end())
			it->second.seconds = seconds;
	}

	std::optional<Entities::Movement> Entities::movement(const IDInfo& unit, int x, int y)
	{
		std::lock_guard lock(g_movementMutex);
		const auto it = g_movements.find(movementKey(unit));
		if (it == g_movements.end())
			return std::nullopt;
		// The walk up to the plot it is shown on (all of it, but for a plot it came back to).
		const auto reached = std::ranges::find(it->second.plots.rbegin(), it->second.plots.rend(), std::pair{ x, y });
		if (reached == it->second.plots.rend())
		{
			it->second.plots.clear();
			return std::nullopt;
		}
		Movement out = it->second;
		out.plots.resize(size_t(std::distance(reached, it->second.plots.rend())));
		it->second.plots.erase(it->second.plots.begin(), it->second.plots.begin() + std::ptrdiff_t(out.plots.size()) - 1);
		it->second.seconds = 0;
		it->second.carried = false;
		// (the plot it is on stays: where the next walk starts)
		return out;
	}

	namespace
	{
		std::mutex g_foundingMutex;
		std::vector<Entities::Founding> g_foundings;
		std::mutex g_launchMutex;
		std::vector<Entities::Launch> g_launches;
		uint64_t g_launchSerial = 0;
	}

	namespace
	{
		// The units whose damage changed lately (MISSION_DAMAGE), when: a battle's collateral damage.
		std::mutex g_damageMutex;
		std::unordered_map<const CvUnit*, std::chrono::steady_clock::time_point> g_damaged;
	}

	void Interface::setWorldBuilder(bool bTurnOn)
	{
		if (bTurnOn == m_worldBuilder)
			return;
		// (Advanced Start's screen closed, by its button to begin the game: the player's empire
		// is done, as the original engine tells the game, and the others in a multiplayer game;
		// the game core then ends Advanced Start, ADVANCEDSTARTACTION_EXIT, its points gold)
		if (!bTurnOn && m_inAdvancedStart && GC.getGame().getActivePlayer() != NO_PLAYER)
			CvMessageControl::getInstance().sendAdvancedStartAction(ADVANCEDSTARTACTION_EXIT, GC.getGame().getActivePlayer(), -1, -1, -1, true);
		m_worldBuilder = bTurnOn;
		if (bTurnOn)
		{
			m_showBeforeWorldBuilder = m_show;
			m_show = INTERFACE_HIDE_ALL;
		}
		else
			m_show = m_showBeforeWorldBuilder;
		m_dirty.set();
		try
		{
			// (the tool palettes start afresh each time, as the executable makes them anew)
			auto wb = py::module_::import("oc4wb");
			if (bTurnOn)
				wb.attr("reset")();
			py::module_::import("CvScreensInterface").attr(bTurnOn ? "showWorldBuilderScreen" : "hideWorldBuilderScreen")();
			if (!bTurnOn)
				wb.attr("reset")();
		}
		catch (py::error_already_set& e)
		{
			std::fprintf(stderr, "[oc4core] world builder: %s\n", e.what());
		}
	}

	void Interface::setInAdvancedStart(bool bAdvancedStart)
	{
		if (bAdvancedStart == m_inAdvancedStart)
			return;
		m_inAdvancedStart = bAdvancedStart;
		if (!bAdvancedStart && m_worldBuilder)
			setWorldBuilder(false);
		m_dirty.set();
	}

	CvPlot* Interface::getMouseOverPlot() { return mouseX >= 0 ? GC.getMap().plot(mouseX, mouseY) : nullptr; }
	CvPlot* Interface::getLookAtPlot() { return cameraX >= 0 ? GC.getMap().plot(cameraX, cameraY) : nullptr; }

	namespace
	{
		std::mutex g_siegeMutex;
		std::set<std::pair<int, int>> g_siegeTowers; // owner, unit id
	}

	void Entities::SetSiegeTower(CvUnitEntity* pEntity, bool show)
	{
		if (!pEntity)
			return;
		const CvUnit& unit = *reinterpret_cast<const CvUnit*>(pEntity);
		std::lock_guard lock(g_siegeMutex);
		if (show)
			g_siegeTowers.insert({ unit.getOwner(), unit.getID() });
		else
			g_siegeTowers.erase({ unit.getOwner(), unit.getID() });
	}

	bool Entities::GetSiegeTower(CvUnitEntity* pEntity)
	{
		return pEntity && siegeTower(*reinterpret_cast<const CvUnit*>(pEntity));
	}

	bool Entities::siegeTower(const CvUnit& unit)
	{
		std::lock_guard lock(g_siegeMutex);
		return g_siegeTowers.contains({ unit.getOwner(), unit.getID() });
	}

	namespace
	{
		// A unit's figures as the capture lays a formation out: each art as often as the unit requires
		// it, the rest round its arts (one figure only: the single unit graphics option's).
		std::vector<const CvArtInfoUnit*> figuresOf(const CvUnit& unit, bool single)
		{
			const EraTypes era = CvPlayerAI::getPlayerNonInl(unit.getOwner()).getCurrentEra();
			const int figures = single ? 1 : std::clamp(unit.getGroupSize(), 1, 12), definitions = unit.getGroupDefinitions();
			std::vector<int> art;
			for (int d = 0; d < definitions; ++d)
				for (int r = 0; r < unit.getUnitGroupRequired(d) && int(art.size()) < figures; ++r)
					art.push_back(d);
			for (int k = int(art.size()); definitions > 0 && k < figures; ++k)
				art.push_back(k % definitions);
			std::vector<const CvArtInfoUnit*> out;
			for (const int d : art)
				if (const CvArtInfoUnit* info = unit.getArtInfo(d, era))
					out.push_back(info);
			return out;
		}
	}

	namespace
	{
		// A battle as its blows tell it. CvUnit::resolveCombat fights a battle out at once, shown or
		// not, and each blow changes a unit's damage, which tells its entity (CvUnit::setDamage's
		// MISSION_DAMAGE): the two units, and the damage each had before it and after its first blows.
		struct Fight
		{
			const CvUnit* unit[2]{};     // attacker, defender
			int turn = -1, slice = -1;   // the game's update it is fought in
			int began[2]{};              // damage before it ...
			bool known[2]{};             // ... if it is known
			int first[2]{ -1, -1 }, second[2]{ -1, -1 }; // damage after its first and second blows (-1: none)
			std::vector<std::pair<int, int>> blows; // each blow in order: the side struck, its damage after it
		};
		std::optional<Fight> g_fight;
		// Each unit's damage when it last told its entity so (the game's thread's own).
		std::unordered_map<const CvUnit*, int> g_damageKnown;
		std::atomic<bool> g_stackBattles{ true };

		void noteAirStrike(const CvUnit& struck);

		// (true: its damage changed, or was not known)
		bool noteBlow(const CvUnit& unit)
		{
			const int damage = unit.getDamage();
			const auto known = g_damageKnown.find(&unit);
			const std::optional<int> before = known != g_damageKnown.end() ? std::optional<int>(known->second) : std::nullopt;
			g_damageKnown[&unit] = damage;
			const bool changed = !before || *before != damage;
			const CvUnit* other = unit.getCombatUnit();
			// (struck outside a battle: by a plane of a group, perhaps)
			if (!other && damage > before.value_or(0))
				noteAirStrike(unit);
			if (!other || !changed)
				return changed;
			const int side = unit.isAttacking() ? 0 : other->isAttacking() ? 1 : -1;
			if (side < 0)
				return changed;
			const CvUnit* const pair[2] = { side == 0 ? &unit : other, side == 0 ? other : &unit };
			const int turn = GC.getGame().getGameTurn(), slice = GC.getGame().getTurnSlice();
			if (!g_fight || g_fight->unit[0] != pair[0] || g_fight->unit[1] != pair[1] || g_fight->turn != turn || g_fight->slice != slice)
			{
				Fight f;
				f.unit[0] = pair[0], f.unit[1] = pair[1];
				f.turn = turn, f.slice = slice;
				// (the other has not been struck yet: its damage is the one it came with)
				f.began[1 - side] = other->getDamage(), f.known[1 - side] = true;
				if (before)
					f.began[side] = *before, f.known[side] = true;
				g_fight = f;
			}
			Fight& f = *g_fight;
			if (f.first[side] < 0)
				f.first[side] = damage;
			else if (f.second[side] < 0)
				f.second[side] = damage;
			f.blows.push_back({ side, damage });
			return changed;
		}
	}

	void Entities::NotifyEntity(CvUnitEntity* pEntity, MissionTypes eMission)
	{
		if (!pEntity)
			return;
		s_missions[pEntity] = eMission;
		// (a battle's end tells both its units' entities once more, their damage the same: not a blow)
		if (eMission == MISSION_DAMAGE && noteBlow(*reinterpret_cast<const CvUnit*>(pEntity)))
		{
			std::lock_guard lock(g_damageMutex);
			g_damaged[reinterpret_cast<const CvUnit*>(pEntity)] = std::chrono::steady_clock::now();
		}
		if (eMission == MISSION_FOUND)
		{
			// (its figures as the capture lays a formation out: each art as often as required)
			const CvUnit& unit = *reinterpret_cast<const CvUnit*>(pEntity);
			Founding f;
			f.x = unit.getX(), f.y = unit.getY(), f.owner = unit.getOwner(), f.direction = int(unit.getFacingDirection(false));
			f.figures = figuresOf(unit, false);
			f.at = std::chrono::steady_clock::now();
			std::lock_guard lock(g_foundingMutex);
			g_foundings.push_back(std::move(f));
		}
	}

	std::vector<Entities::Founding> Entities::foundings()
	{
		const auto now = std::chrono::steady_clock::now();
		std::lock_guard lock(g_foundingMutex);
		std::erase_if(g_foundings, [&](const Founding& f) { return now - f.at > std::chrono::seconds(6); });
		return g_foundings;
	}

	std::vector<Entities::Launch> Entities::launches()
	{
		const auto now = std::chrono::steady_clock::now();
		std::lock_guard lock(g_launchMutex);
		std::erase_if(g_launches, [&](const Launch& l) { return now - l.at > std::chrono::duration<float>(l.seconds); });
		return g_launches;
	}

	namespace
	{
		std::mutex g_battleMutex;
		std::vector<Entities::Battle> g_battles;
		uint64_t g_battleSerial = 0;
		std::chrono::steady_clock::time_point g_lastSlice{};

		std::chrono::steady_clock::time_point battleEnd(const Entities::Battle& b)
		{
			return b.start + std::chrono::milliseconds(int(1000 * render::kBattleSliceSeconds * float(b.slices) / std::max(b.speed, 0.1f)) + 500);
		}
	}

	namespace
	{
		std::mutex g_actionMutex;
		std::vector<Entities::Action> g_actions;

		// A mission a unit acts out: how (render::UnitView::action), where, the effect its entity
		// event sets off there, how long (its mission time, in the game's updates).
		Entities::Action actionOf(MissionTypes m, const CvUnit& unit, const CvPlot* target, float missionTime)
		{
			Entities::Action a;
			a.unit = unit.getIDInfo();
			a.mission = m == MISSION_PILLAGE ? 1 : m == MISSION_CAPTURED ? 3 : 2;
			a.targetX = target ? target->getX() : unit.getX();
			a.targetY = target ? target->getY() : unit.getY();
			if (const int event = GC.getMissionInfo(m).getEntityEvent(); event >= 0 && event < GC.getNumEntityEventInfos())
				if (const EffectTypes e = GC.getEntityEventInfo(EntityEventTypes(event)).getEffectType(0); e >= 0 && e < GC.getNumEffectInfos())
					a.effect = GC.getEffectInfo(e).getType();
			a.seconds = std::clamp(missionTime * render::kBattleSliceSeconds, 0.6f, 6.0f);
			if (unit.getDomainType() == DOMAIN_AIR)
				a.seconds = std::max(a.seconds, 3.0f); // (flown there and back: render::MapView's flight)
			a.start = std::chrono::steady_clock::now();
			return a;
		}
	}

	namespace
	{
		// A stack attack's battles and a group of planes' strikes, played after the fact.
		std::mutex g_replayMutex;
		std::deque<Entities::Replay> g_replays;
		// The active player's planes whose strike of this turn is shown, or is to be played (their
		// ids; the game's thread's own).
		std::set<int> g_strikers;
		int g_strikersTurn = -1;

		std::chrono::steady_clock::time_point replayEnd(const Entities::Replay& r)
		{
			if (r.air)
				return r.strike.start + std::chrono::milliseconds(int(1000 * r.strike.seconds) + 200);
			return r.battle.start + std::chrono::milliseconds(int(1000 * render::kBattleSliceSeconds * float(r.battle.slices) / std::max(r.battle.speed, 0.1f)) + 250);
		}

		// The one playing: the first, begun when the one before it is over. (g_replayMutex held)
		Entities::Replay* playingReplay()
		{
			const auto now = std::chrono::steady_clock::now();
			while (!g_replays.empty() && g_replays.front().started && now > replayEnd(g_replays.front()))
				g_replays.pop_front();
			if (g_replays.empty())
				return nullptr;
			Entities::Replay& playing = g_replays.front();
			if (!playing.started)
			{
				// (the game has gone on, and the player waits for them: faster than a battle shown,
				// and faster still while others wait behind it; a battle the game shows, at its pace)
				const float speed = g_replays.size() > 1 ? 2.0f : playing.shown ? 1.0f : 1.5f;
				playing.started = true;
				playing.battle.start = playing.strike.start = now;
				playing.battle.speed = speed;
				if (playing.air)
					playing.strike.seconds = std::max(playing.strike.seconds / speed, 1.5f);
			}
			return &playing;
		}

		void strikersOfTurn()
		{
			if (const int turn = GC.getGame().getGameTurn(); g_strikersTurn != turn)
				g_strikers.clear(), g_strikersTurn = turn;
		}

		// A plane's mission the game shows itself: not to be played again after the fact.
		void airShown(const CvUnit& plane)
		{
			if (plane.getOwner() != GC.getGame().getActivePlayer())
				return;
			strikersOfTurn();
			g_strikers.insert(plane.getID());
			const IDInfo id = plane.getIDInfo();
			const int turn = GC.getGame().getGameTurn(), slice = GC.getGame().getTurnSlice();
			std::lock_guard lock(g_replayMutex);
			const size_t dropped = std::erase_if(g_replays, [&](const Entities::Replay& r) {
				return r.air && r.strike.unit.eOwner == id.eOwner && r.strike.unit.iID == id.iID && r.turn == turn && r.slice == slice;
			});
			if (dropped && std::getenv("OC4_PLAY_LOG"))
				std::printf("  (the game shows unit %d's strike itself)\n", id.iID);
		}

		// A unit struck outside a battle. A group of planes strikes at once and unseen
		// (CvUnit::updateAirStrike's bQuick: CvUnit::airStrike damages the plot's defender, and those
		// round it, and no mission comes): the active player's plane that did it has moved, has
		// attacked, and looks at that plot (its recon plot, which the strike sets; asked of the
		// game's Python: the DLL does not export them), and has not been seen doing it this turn.
		// Its strike is flown after the fact, as the game shows a single plane's. (Not a missile's,
		// gone with its strike.)
		void noteAirStrike(const CvUnit& struck)
		{
			if (!g_stackBattles)
				return;
			CvGame& game = GC.getGame();
			const PlayerTypes active = game.getActivePlayer();
			const CvPlot* at = struck.plot();
			if (active == NO_PLAYER || !at || struck.getTeam() == game.getActiveTeam() || !at->isActiveVisible(false))
				return;
			const CvPlayer& me = CvPlayerAI::getPlayerNonInl(active);
			if (me.isOption(PLAYEROPTION_QUICK_ATTACK))
				return;
			strikersOfTurn();
			std::vector<const CvUnit*> moved;
			int iter = 0;
			for (const CvUnit* u = me.firstUnit(&iter); u; u = me.nextUnit(&iter))
				if (u->getDomainType() == DOMAIN_AIR && u->hasMoved() && !u->isFighting() && !u->isSuicide() && !g_strikers.contains(u->getID()))
					moved.push_back(u);
			if (moved.empty())
				return;
			const CvUnit* striker = nullptr;
			try
			{
				const py::object player = py::module_::import("CvPythonExtensions").attr("CyGlobalContext")().attr("getPlayer")(int(active));
				for (const CvUnit* u : moved)
				{
					const py::object unit = player.attr("getUnit")(u->getID());
					if (!unit.attr("isMadeAttack")().cast<bool>())
						continue;
					const py::object recon = unit.attr("getReconPlot")();
					if (recon.is_none() || recon.attr("isNone")().cast<bool>())
						continue;
					if (recon.attr("getX")().cast<int>() == at->getX() && recon.attr("getY")().cast<int>() == at->getY())
					{
						striker = u;
						break;
					}
				}
			}
			catch (py::error_already_set& e)
			{
				std::fprintf(stderr, "[oc4core] air strike: %s\n", e.what());
				return;
			}
			if (!striker)
				return;
			g_strikers.insert(striker->getID());
			Entities::Replay replay;
			replay.air = true;
			replay.turn = game.getGameTurn(), replay.slice = game.getTurnSlice();
			replay.strike = actionOf(MISSION_AIRSTRIKE, *striker, at, float(GC.getMissionInfo(MISSION_AIRSTRIKE).getTime()));
			{
				std::lock_guard lock(g_battleMutex);
				replay.battle.serial = ++g_battleSerial;
			}
			if (std::getenv("OC4_PLAY_LOG"))
				std::printf("  stack air strike %llu: unit %d at %d,%d on %d,%d, %.2fs\n", static_cast<unsigned long long>(replay.battle.serial),
					striker->getID(), striker->getX(), striker->getY(), at->getX(), at->getY(), replay.strike.seconds);
			std::lock_guard lock(g_replayMutex);
			g_replays.push_back(std::move(replay));
		}
	}

	namespace
	{
		// The other units on a defender's plot its attacker's collateral damage hit
		// (CvUnit::collateralCombat damaged them just now: each told its entity so).
		int collateralAt(const CvUnit& defender)
		{
			int hit = 0;
			const auto now = std::chrono::steady_clock::now();
			std::lock_guard lock(g_damageMutex);
			if (const CvPlot* at = defender.plot())
				for (int i = 0; i < at->getNumUnits(); ++i)
					if (const CvUnit* u = at->getUnitByIndex(i); u && u != &defender)
						if (const auto it = g_damaged.find(u); it != g_damaged.end() && now - it->second < std::chrono::milliseconds(50))
							++hit;
			g_damaged.clear();
			return hit;
		}
	}

	std::vector<Entities::Action> Entities::actions()
	{
		const auto now = std::chrono::steady_clock::now();
		std::vector<Action> out;
		{
			std::lock_guard lock(g_actionMutex);
			std::erase_if(g_actions, [&](const Action& a) { return std::chrono::duration<float>(now - a.start).count() > a.seconds + 1; });
			out = g_actions;
		}
		// (and the strike of a group's plane, played after the fact)
		std::lock_guard lock(g_replayMutex);
		if (const Replay* playing = playingReplay(); playing && playing->air)
			out.push_back(playing->strike);
		return out;
	}

	namespace
	{
		Entities::Ghost ghostOf(const CvUnit& unit, float health);
	}

	void Entities::AddMission(const CvMissionDefinition* pDefinition)
	{
		if (!pDefinition)
			return;
		if (pDefinition->getMissionType() == MISSION_SURRENDER)
		{
			// (CvUnit::updateCombat: its mission time is the combat timer before the surrender's is set,
			// so the length is the mission's own, MISSION_SURRENDER's iTime: 10 updates, 2.5 s in Wine)
			const CvUnit* attacker = pDefinition->getUnit(BATTLE_UNIT_ATTACKER);
			const CvUnit* defender = pDefinition->getUnit(BATTLE_UNIT_DEFENDER);
			if (!attacker || !defender)
				return;
			Battle b;
			b.attacker = attacker->getIDInfo(), b.defender = defender->getIDInfo();
			b.attackerX = attacker->getX(), b.attackerY = attacker->getY(), b.defenderX = defender->getX(), b.defenderY = defender->getY();
			b.surrender = true;
			b.slices = std::max(1, GC.getMissionInfo(MISSION_SURRENDER).getTime());
			b.start = std::chrono::steady_clock::now();
			std::lock_guard lock(g_battleMutex);
			b.serial = ++g_battleSerial;
			g_battles.push_back(std::move(b));
			if (std::getenv("OC4_PLAY_LOG"))
				std::printf("  surrender %llu: %d slices\n", static_cast<unsigned long long>(g_battleSerial), g_battles.back().slices);
			return;
		}
		if (pDefinition->getMissionType() == MISSION_NUKE)
		{
			// (CvUnit::nuke: the game kills the nuke right after, so its figures are kept; shot
			// down, its defender is the nuke itself)
			const CvUnit* unit = pDefinition->getUnit(BATTLE_UNIT_ATTACKER);
			const CvPlot* target = pDefinition->getPlot();
			if (!unit || !target)
				return;
			Launch l;
			l.x = unit->getX(), l.y = unit->getY();
			l.owner = unit->getOwner(), l.shownOwner = unit->getVisualOwner(GC.getGame().getActiveTeam());
			l.direction = int(unit->getFacingDirection(false));
			l.targetX = target->getX(), l.targetY = target->getY();
			l.intercepted = pDefinition->getUnit(BATTLE_UNIT_DEFENDER) != nullptr;
			if (const char* type = GC.getUnitInfo(unit->getUnitType()).getType())
				l.type = type;
			l.figures = figuresOf(*unit, false);
			// (MISSION_NUKE's iTime, 40 of the game's updates: 10 s)
			l.seconds = std::max(pDefinition->getMissionTime(), 1.0f) * render::kBattleSliceSeconds;
			l.at = std::chrono::steady_clock::now();
			std::lock_guard lock(g_launchMutex);
			l.serial = ++g_launchSerial;
			if (std::getenv("OC4_PLAY_LOG"))
				std::printf("  nuke launched from %d,%d at %d,%d%s: %.1fs\n", l.x, l.y, l.targetX, l.targetY, l.intercepted ? ", shot down" : "", l.seconds);
			g_launches.push_back(std::move(l));
			return;
		}
		if (const MissionTypes m = pDefinition->getMissionType(); m != MISSION_BEGIN_COMBAT)
		{
			// (the missions the units act out)
			if (m != MISSION_PILLAGE && m != MISSION_BOMBARD && m != MISSION_RANGE_ATTACK && m != MISSION_AIRSTRIKE && m != MISSION_AIRBOMB &&
				m != MISSION_PARADROP && m != MISSION_RECON && m != MISSION_CAPTURED)
				return;
			const CvUnit* unit = pDefinition->getUnit(BATTLE_UNIT_ATTACKER);
			if (!unit)
				return;
			Action a = actionOf(m, *unit, pDefinition->getPlot(), pDefinition->getMissionTime());
			if (unit->getDomainType() == DOMAIN_AIR)
				airShown(*unit);
			if (std::getenv("OC4_PLAY_LOG"))
				std::printf("  action %d of unit %d: %.2fs at %d,%d%s%s\n", a.mission, a.unit.iID, a.seconds, a.targetX, a.targetY, a.effect.empty() ? "" : ", ", a.effect.c_str());
			// (a plane intercepted: the interceptor shoots at it over the plot it flies to, a SAM its
			// missile; a plane flies there as to a strike)
			const CvUnit* interceptor = (m == MISSION_AIRSTRIKE || m == MISSION_PARADROP) ? pDefinition->getUnit(BATTLE_UNIT_DEFENDER) : nullptr;
			std::lock_guard lock(g_actionMutex);
			if (interceptor && interceptor != unit)
			{
				a.mission = 5; // (it is shot at on its way: it strikes nothing)
				Action i = a;
				i.unit = interceptor->getIDInfo();
				i.mission = interceptor->getDomainType() == DOMAIN_AIR ? 6 : 4;
				i.effect.clear();
				if (std::getenv("OC4_PLAY_LOG"))
					std::printf("  intercepted by unit %d (%s)\n", i.unit.iID, i.mission == 4 ? "from the ground" : "in the air");
				g_actions.push_back(std::move(i));
			}
			g_actions.push_back(std::move(a));
			return;
		}
		const auto& def = *static_cast<const CvBattleDefinition*>(pDefinition);
		const CvUnit* attacker = def.getUnit(BATTLE_UNIT_ATTACKER);
		const CvUnit* defender = def.getUnit(BATTLE_UNIT_DEFENDER);
		if (!attacker || !defender)
			return;
		Battle b;
		b.attacker = attacker->getIDInfo(), b.defender = defender->getIDInfo();
		b.attackerX = attacker->getX(), b.attackerY = attacker->getY(), b.defenderX = defender->getX(), b.defenderY = defender->getY();
		b.collateral = collateralAt(*defender);
		for (int i = 0; i < def.getNumBattleRounds(); ++i)
		{
			const CvBattleRound& r = def.getBattleRound(i);
			Battle::Round& round = b.rounds.emplace_back();
			round.ranged = r.isRangedRound();
			for (int side = 0; side < BATTLE_UNIT_COUNT; ++side)
			{
				round.killed[side] = r.getNumKilled(BattleUnitTypes(side));
				round.alive[side] = r.getNumAlive(BattleUnitTypes(side));
			}
		}
		for (int side = 0; side < BATTLE_UNIT_COUNT; ++side)
			b.firstStrikes[side] = def.getFirstStrikes(BattleUnitTypes(side));
		// (its length in the DLL's updates: the combat timer it set, as the mission time says at
		// Utility::getSecsPerTurn's 1 second a turn)
		b.slices = std::max(1, int(std::lround(def.getMissionTime() / 1.0f)));
		b.start = std::chrono::steady_clock::now();
		// A multiplayer game is not held for it: every player's game runs the host's frames
		// together, and one held would hold them all (a click's order coming back seconds later).
		// It plays as a stack attack's does, its two units kept as they were before it.
		if (Net::get().active())
		{
			Replay replay;
			replay.shown = true;
			for (int side = 0; side < BATTLE_UNIT_COUNT; ++side)
			{
				const CvUnit& unit = side == BATTLE_UNIT_ATTACKER ? *attacker : *defender;
				const int most = unit.maxHitPoints();
				const int before = def.getDamage(BattleUnitTypes(side), BATTLE_TIME_BEGIN);
				replay.unit[side] = ghostOf(unit, most > 0 ? 1 - float(std::clamp(before, 0, most)) / float(most) : 1.0f);
			}
			{
				std::lock_guard lock(g_battleMutex);
				b.serial = ++g_battleSerial;
			}
			if (std::getenv("OC4_PLAY_LOG"))
				std::printf("  battle %llu (played beside the game): %zu rounds, %d slices\n", static_cast<unsigned long long>(b.serial), b.rounds.size(), b.slices);
			replay.battle = std::move(b);
			replay.turn = GC.getGame().getGameTurn(), replay.slice = GC.getGame().getTurnSlice();
			std::lock_guard lock(g_replayMutex);
			g_replays.push_back(std::move(replay));
			return;
		}
		std::lock_guard lock(g_battleMutex);
		b.serial = ++g_battleSerial;
		g_battles.push_back(std::move(b));
		if (std::getenv("OC4_PLAY_LOG"))
			std::printf("  battle %llu: %zu rounds (%d ranged), %d slices, first strikes %d/%d\n", static_cast<unsigned long long>(g_battleSerial),
				g_battles.back().rounds.size(), def.getNumRangedRounds(), g_battles.back().slices, g_battles.back().firstStrikes[0], g_battles.back().firstStrikes[1]);
		// (each round: ranged or not, the figures killed in it and those left, attacker / defender)
		if (std::getenv("OC4_PLAY_LOG"))
			for (const Battle::Round& r : g_battles.back().rounds)
				std::printf("    round%s: killed %d/%d, alive %d/%d\n", r.ranged ? " (ranged)" : "", r.killed[0], r.killed[1], r.alive[0], r.alive[1]);
	}

	namespace
	{
		void forgetDamage(const CvUnit* unit)
		{
			g_damageKnown.erase(unit);
			if (g_fight && (g_fight->unit[0] == unit || g_fight->unit[1] == unit))
				g_fight.reset();
		}

		// The figures a unit shows with this damage (CvUnit::getSubUnitsAlive(int), which the DLL
		// does not export: only the one of its damage now).
		int figuresAlive(const CvUnit& unit, int damage)
		{
			const int most = unit.maxHitPoints(), size = std::max(unit.getGroupSize(), 1);
			if (most <= 0 || damage >= most)
				return 0;
			return std::max(1, (size * (most - damage) + most / (size * 2 + 1)) / most);
		}

		// A battle's rounds, as CvUnit::planBattle lays them out, from the figures each side began
		// with and those it loses to the first strikes' blows (or in the whole of it, when both
		// sides are ranged: then every round is) and after them. The first strikes' rounds first, then
		// two or more; the loser's last figure falls in the last, those lost at range in a ranged
		// round and the others in a later one (the winner's before the last two), each picked at
		// random; a round kills no more than the smaller side has figures, nor more of a side than
		// the other has left to do it; a round more after four lay-outs that do not hold. (The
		// random numbers are this engine's, not the game's; and the units' own wave sizes, not
		// exported, are left out.)
		std::vector<Entities::Battle::Round> planRounds(const int began[2], const int rangedKilled[2], const int meleeKilled[2], int strikeRounds,
			bool bothRanged, uint64_t seed)
		{
			using Round = Entities::Battle::Round;
			std::mt19937 random{ uint32_t(seed * 2654435761u + 12345u) };
			const auto pick = [&](int below) { return below <= 1 ? 0 : int(random() % uint32_t(below)); };
			// (CvUnit::increaseBattleRounds: a ranged round when both are ranged, else a melee one)
			int ranged = strikeRounds + (bothRanged ? 1 : 0), melee = bothRanged ? 0 : 1;
			std::vector<Round> rounds;
			for (int tries = 4; ranged + melee < 40; ++tries)
			{
				if (tries >= 4)
					++(bothRanged ? ranged : melee), tries = 0;
				rounds.assign(size_t(ranged + melee), {});
				for (int side = 0; side < 2; ++side)
				{
					int far = std::max(rangedKilled[side], 0), near = std::max(meleeKilled[side], 0);
					const bool loser = far + near > 0 && began[side] - far - near <= 0;
					if (loser)
						++rounds.back().killed[side], near > 0 ? --near : --far;
					for (; far > 0; --far)
						++rounds[size_t(pick(ranged))].killed[side];
					for (; near > 0; --near)
						++rounds[size_t(std::min(ranged + pick(melee - (loser ? 1 : 2)), ranged + melee - 1))].killed[side];
					int alive = began[side];
					for (size_t r = 0; r < rounds.size(); ++r)
						rounds[r].ranged = int(r) < ranged, alive -= rounds[r].killed[side], rounds[r].alive[side] = alive;
				}
				const bool holds = std::ranges::all_of(rounds, [](const Round& r) {
					const int wave = std::min(r.alive[0] + r.killed[0], r.alive[1] + r.killed[1]);
					return r.killed[0] + r.killed[1] <= wave && r.killed[0] <= r.alive[1] && r.killed[1] <= r.alive[0];
				});
				if (holds)
					return rounds;
			}
			// (none holds: all in one round)
			Round all;
			all.ranged = bothRanged;
			for (int side = 0; side < 2; ++side)
			{
				all.killed[side] = std::max(rangedKilled[side], 0) + std::max(meleeKilled[side], 0);
				all.alive[side] = std::max(began[side] - all.killed[side], 0);
			}
			return { all };
		}

		// The most first strikes a unit can have over the other in their battle (CvUnit::setCombatUnit:
		// its own and as many of its chances as the game drew, none against one immune to them; the
		// other's own taken off). The number drawn is told nowhere, and none of this is exported:
		// asked of the game's Python.
		int firstStrikesOver(const CvUnit& unit, const CvUnit& other)
		{
			try
			{
				const py::object gc = py::module_::import("CvPythonExtensions").attr("CyGlobalContext")();
				const auto of = [&](const CvUnit& u) { return gc.attr("getPlayer")(int(u.getOwner())).attr("getUnit")(u.getID()); };
				const py::object mine = of(unit), theirs = of(other);
				const int most = theirs.attr("immuneToFirstStrikes")().cast<bool>() ? 0
					: mine.attr("firstStrikes")().cast<int>() + mine.attr("chanceFirstStrikes")().cast<int>();
				const int least = mine.attr("immuneToFirstStrikes")().cast<bool>() ? 0 : theirs.attr("firstStrikes")().cast<int>();
				return std::max(most - least, 0);
			}
			catch (py::error_already_set& e)
			{
				std::fprintf(stderr, "[oc4core] first strikes: %s\n", e.what());
				return 0;
			}
		}

		Entities::Ghost ghostOf(const CvUnit& unit, float health)
		{
			Entities::Ghost g;
			g.x = unit.getX(), g.y = unit.getY();
			g.owner = unit.getOwner(), g.shownOwner = unit.getVisualOwner(GC.getGame().getActiveTeam());
			g.direction = int(unit.getFacingDirection(false));
			if (const char* type = GC.getUnitInfo(unit.getUnitType()).getType())
				g.type = type;
			g.figures = figuresOf(unit, gDLL->getGraphicOption(GRAPHICOPTION_SINGLE_UNIT_GRAPHICS));
			if (unit.getLeaderUnitType() != NO_UNIT)
				g.leaderEra = int(CvPlayerAI::getPlayerNonInl(unit.getOwner()).getCurrentEra());
			if (const char* button = unit.getButton())
				g.button = button;
			g.health = health;
			g.air = unit.getDomainType() == DOMAIN_AIR;
			g.sea = unit.getDomainType() == DOMAIN_SEA;
			g.siegeTower = Entities::siegeTower(unit);
			return g;
		}
	}

	void Entities::setStackBattles(bool on) { g_stackBattles = on; }
	bool Entities::stackBattles() { return g_stackBattles; }

	void Entities::RemoveUnitFromBattle(CvUnit* pUnit)
	{
		// The game ends a battle: its attacker's first. One fought out in this very update was not
		// shown (a shown one ends updates later, when its timer has run out): a stack attack's.
		if (!pUnit || !g_fight || g_fight->unit[0] != pUnit)
			return;
		const Fight fight = *g_fight;
		g_fight.reset();
		const CvUnit* const attacker = fight.unit[0];
		const CvUnit* const defender = fight.unit[1];
		if (!g_stackBattles || fight.turn != GC.getGame().getGameTurn() || fight.slice != GC.getGame().getTurnSlice() || attacker->getCombatUnit() != defender)
			return;
		// Those the game would have shown but for the stack (CvUnit::isCombatVisible: a human's attack
		// without Quick Combat (Offense), an attack on a human without Quick Combat (Defense); a unit
		// type's own bQuickCombat is not exported, and no unit of the game has it), where the active
		// player sees them.
		const CvPlot* at = defender->plot();
		if (!at || !attacker->plot() || !at->isActiveVisible(false) || attacker->getDomainType() == DOMAIN_AIR)
			return;
		const CvPlayer& mine = CvPlayerAI::getPlayerNonInl(attacker->getOwner());
		const CvPlayer& theirs = CvPlayerAI::getPlayerNonInl(defender->getOwner());
		if (mine.isHuman() ? mine.isOption(PLAYEROPTION_QUICK_ATTACK) : !theirs.isHuman() || theirs.isOption(PLAYEROPTION_QUICK_DEFENSE))
			return;
		Replay replay;
		Battle& b = replay.battle;
		b.attacker = attacker->getIDInfo(), b.defender = defender->getIDInfo();
		b.attackerX = attacker->getX(), b.attackerY = attacker->getY(), b.defenderX = defender->getX(), b.defenderY = defender->getY();
		b.collateral = collateralAt(*defender);
		int began[2]{}, ended[2]{};
		for (int side = 0; side < 2; ++side)
		{
			const CvUnit& unit = *fight.unit[side];
			// (its damage before: as last told; else its first blow less one blow, each blow of a
			// battle the same; else none, or all but a point if that one blow killed it)
			int before = fight.began[side];
			if (!fight.known[side])
				before = fight.second[side] >= 0 ? std::max(fight.first[side] - (fight.second[side] - fight.first[side]), 0)
					: fight.first[side] >= unit.maxHitPoints() ? unit.maxHitPoints() - 1 : 0;
			began[side] = figuresAlive(unit, before), ended[side] = figuresAlive(unit, unit.getDamage());
			began[side] = std::max(began[side], std::max(ended[side], 1));
			replay.unit[side] = ghostOf(unit, unit.maxHitPoints() > 0 ? 1 - float(before) / float(unit.maxHitPoints()) : 1.0f);
		}
		{
			std::lock_guard lock(g_battleMutex);
			b.serial = ++g_battleSerial;
		}
		if (!defender->canFight())
		{
			// (one that cannot fight gives itself up, as MISSION_SURRENDER shows it)
			b.surrender = true;
			b.slices = std::max(1, GC.getMissionInfo(MISSION_SURRENDER).getTime());
		}
		else
		{
			// The first strikes that hit (CvUnit::resolveCombat counts a ranged unit's: its blows
			// while it has first strikes left, the other none; no blow tells so): the battle's
			// first blows, all on the same side, as many as the striker can have had over it. With
			// chances of first strikes, one that did not come through may be counted.
			const bool bothRanged = attacker->isRanged() && defender->isRanged();
			int struck = -1, lead = 0;
			for (const auto& [side, damage] : fight.blows)
			{
				if (struck < 0)
					struck = side;
				if (side != struck)
					break;
				++lead;
			}
			const int strikes = lead > 0 && fight.unit[1 - struck]->isRanged() ? std::min(lead, firstStrikesOver(*fight.unit[1 - struck], *fight.unit[struck])) : 0;
			// (the figures lost at range: to the first strikes; all of them, when both are ranged)
			int rangedKilled[2]{}, meleeKilled[2]{};
			for (int side = 0; side < 2; ++side)
			{
				const int lost = std::max(began[side] - ended[side], 0);
				if (bothRanged)
					rangedKilled[side] = lost;
				else if (strikes > 0 && side == struck)
					rangedKilled[side] = std::clamp(began[side] - figuresAlive(*fight.unit[side], fight.blows[size_t(strikes) - 1].second), 0, lost);
				meleeKilled[side] = lost - rangedKilled[side];
			}
			if (strikes > 0)
				b.firstStrikes[1 - struck] = strikes;
			b.rounds = planRounds(began, rangedKilled, meleeKilled, strikes > 0 ? std::max(strikes, rangedKilled[struck] / strikes) : 0, bothRanged, b.serial);
			// (CvUnit::planBattle's length: 4 updates to set up, 6 a round, 4 to end, 6 more with a
			// siege tower or when a great general's unit falls)
			const bool general = (attacker->getLeaderUnitType() != NO_UNIT && ended[0] == 0) || (defender->getLeaderUnitType() != NO_UNIT && ended[1] == 0);
			b.slices = 8 + 6 * int(b.rounds.size()) + (general || replay.unit[0].siegeTower ? 6 : 0);
		}
		if (std::getenv("OC4_PLAY_LOG"))
		{
			std::printf("  stack battle %llu: unit %d at %d,%d on unit %d at %d,%d, figures %d>%d / %d>%d, %zu rounds, %d slices, first strikes %d/%d%s\n",
				static_cast<unsigned long long>(b.serial), b.attacker.iID, b.attackerX, b.attackerY, b.defender.iID, b.defenderX, b.defenderY,
				began[0], ended[0], began[1], ended[1], b.rounds.size(), b.slices, b.firstStrikes[0], b.firstStrikes[1], b.surrender ? " (surrender)" : "");
			for (const Battle::Round& r : b.rounds)
				std::printf("    round%s: killed %d/%d, alive %d/%d\n", r.ranged ? " (ranged)" : "", r.killed[0], r.killed[1], r.alive[0], r.alive[1]);
			// (its blows in order: A, the attacker struck; D, the defender)
			std::string blows;
			for (const auto& [side, damage] : fight.blows)
				blows += side == 0 ? 'A' : 'D';
			std::printf("    blows: %s\n", blows.c_str());
		}
		replay.turn = fight.turn, replay.slice = fight.slice;
		std::lock_guard lock(g_replayMutex);
		g_replays.push_back(std::move(replay));
	}

	std::optional<Entities::Replay> Entities::replay()
	{
		std::lock_guard lock(g_replayMutex);
		const Replay* playing = playingReplay();
		return playing && !playing->air ? std::optional<Replay>(*playing) : std::nullopt;
	}

	bool Entities::replaying()
	{
		std::lock_guard lock(g_replayMutex);
		return playingReplay() != nullptr;
	}

	bool Entities::replayingAfterTheFact()
	{
		std::lock_guard lock(g_replayMutex);
		const Replay* playing = playingReplay();
		return playing && !playing->shown;
	}

	void Entities::skipReplays()
	{
		std::lock_guard lock(g_replayMutex);
		if (std::getenv("OC4_PLAY_LOG") && !g_replays.empty())
			std::printf("  stack battles skipped: %zu\n", g_replays.size());
		g_replays.clear();
	}

	uint64_t Entities::lastReplay()
	{
		// (asked while the game fights them: none is begun for it)
		std::lock_guard lock(g_replayMutex);
		return g_replays.empty() ? 0 : g_replays.back().battle.serial;
	}

	bool Entities::replaysOver(uint64_t serial)
	{
		std::lock_guard lock(g_replayMutex);
		return !playingReplay() || g_replays.front().battle.serial > serial;
	}

	std::vector<std::pair<int, int>> Entities::replayPlots()
	{
		std::vector<std::pair<int, int>> plots;
		std::lock_guard lock(g_replayMutex);
		if (playingReplay())
			for (const Replay& r : g_replays)
				if (!r.air && std::ranges::find(plots, std::pair{ r.battle.defenderX, r.battle.defenderY }) == plots.end())
					plots.push_back({ r.battle.defenderX, r.battle.defenderY });
		return plots;
	}

	std::vector<Entities::Battle> Entities::battles()
	{
		const auto now = std::chrono::steady_clock::now();
		std::lock_guard lock(g_battleMutex);
		// (battleWait, on the game's thread, ends them; here only one left over for long)
		std::erase_if(g_battles, [&](const Battle& b) { return now > battleEnd(b) + std::chrono::seconds(10); });
		return g_battles;
	}

	bool Entities::battleWait()
	{
		const auto now = std::chrono::steady_clock::now();
		std::lock_guard lock(g_battleMutex);
		// A battle is over when its time is up and the game has ended it (its attacker fights no
		// more): the game counts its own updates, which slow frames make later than the clock,
		// and its figures stay as the battle left them until then (the dead not seen again).
		std::erase_if(g_battles, [&](const Battle& b) {
			if (now <= battleEnd(b))
				return false;
			const CvUnit* attacker = ::getUnit(b.attacker);
			return !attacker || !attacker->isFighting() || now > battleEnd(b) + std::chrono::seconds(10);
		});
		if (g_battles.empty())
			return false;
		if (now - g_lastSlice < std::chrono::milliseconds(int(1000 * render::kBattleSliceSeconds)))
			return true;
		g_lastSlice = now;
		return false;
	}

	bool Entities::resting(const CvUnit& unit)
	{
		if (!unit.isWaiting())
			return false;
		const auto it = s_missions.find(&unit);
		if (it == s_missions.end())
			return true;
		return it->second == MISSION_FORTIFY || it->second == MISSION_SLEEP || it->second == MISSION_SENTRY || it->second == MISSION_HEAL;
	}

	// ---------------------------------------------------------------- cities

	namespace
	{
		CvCity* cityOf(const IDInfo& info)
		{
			if (info.eOwner < 0 || info.eOwner >= GC.getMAX_PLAYERS())
				return nullptr;
			return CvPlayerAI::getPlayerNonInl(info.eOwner).getCity(info.iID);
		}
	}

	void Interface::selectionChanged()
	{
		for (const InterfaceDirtyBits bit : { SelectionButtons_DIRTY_BIT, InfoPane_DIRTY_BIT, PlotListButtons_DIRTY_BIT, CitizenButtons_DIRTY_BIT,
				 CityScreen_DIRTY_BIT, SelectionCamera_DIRTY_BIT, Help_DIRTY_BIT, MiscButtons_DIRTY_BIT })
			m_dirty[bit] = true;
	}

	void Interface::cityScreenChanged(bool wasUp)
	{
		if (wasUp && !isCityScreenUp())
		{
			for (const IDInfo& id : m_citiesShown)
				if (CvCity* c = cityOf(id); c && c->getOwner() == id.eOwner)
					c->updateSelectedCity(true);
			m_citiesShown.clear();
		}
		// (the coloured plots too: the city's worked plots are circled only while its screen is up,
		// and the city may have been selected already, by the first click of a double click on its
		// bar, so the selection alone does not say they changed)
		if (isCityScreenUp() != wasUp)
			for (const InterfaceDirtyBits bit : { PercentButtons_DIRTY_BIT, ResearchButtons_DIRTY_BIT, GameData_DIRTY_BIT, Score_DIRTY_BIT, ColoredPlots_DIRTY_BIT })
				m_dirty[bit] = true;
	}

	void Interface::selectCity(CvCity* pNewValue, bool /*bTestProduction*/)
	{
		const bool wasUp = isCityScreenUp();
		if (wasUp)
			m_citiesShown.push_back(getHeadSelectedCity()->getIDInfo());
		m_cities.clear();
		if (pNewValue)
		{
			leaveInterfaceMode(); // (as the original's: a city selected ends Go To)
			m_cities.insertAtEnd(pNewValue->getIDInfo());
			m_cityScreen = true;
			lookAtX = pNewValue->getX();
			lookAtY = pNewValue->getY();
		}
		selectionChanged();
		cityScreenChanged(wasUp);
	}

	void Interface::addSelectedCity(CvCity* pNewValue, bool bToggle)
	{
		if (!pNewValue)
			return;
		for (CLLNode<IDInfo>* n = m_cities.head(); n; n = m_cities.next(n))
			if (n->m_data.eOwner == pNewValue->getOwner() && n->m_data.iID == pNewValue->getID())
			{
				if (bToggle)
					m_cities.deleteNode(n);
				selectionChanged();
				return;
			}
		m_cities.insertAtEnd(pNewValue->getIDInfo());
		selectionChanged();
	}

	void Interface::clearSelectedCities()
	{
		const bool wasUp = isCityScreenUp();
		if (wasUp)
			m_citiesShown.push_back(getHeadSelectedCity()->getIDInfo());
		m_cities.clear();
		m_cityScreen = false;
		selectionChanged();
		cityScreenChanged(wasUp);
	}

	bool Interface::isCitySelected(CvCity* pCity)
	{
		for (CLLNode<IDInfo>* n = m_cities.head(); pCity && n; n = m_cities.next(n))
			if (n->m_data.eOwner == pCity->getOwner() && n->m_data.iID == pCity->getID())
				return true;
		return false;
	}

	CvCity* Interface::getHeadSelectedCity()
	{
		// Cities lost since are dropped on the way.
		while (CLLNode<IDInfo>* n = m_cities.head())
		{
			if (CvCity* c = cityOf(n->m_data); c && c->getOwner() == n->m_data.eOwner)
				return c;
			m_cities.deleteNode(n);
		}
		m_cityScreen = false;
		return nullptr;
	}

	void Interface::lookAtCityOffset(int iCity)
	{
		const PlayerTypes active = GC.getGame().getActivePlayer();
		if (active == NO_PLAYER || m_quietFocus)
			return;
		if (const CvCity* city = CvPlayerAI::getPlayerNonInl(active).getCity(iCity))
		{
			lookAtX = city->getX();
			lookAtY = city->getY();
		}
	}

	bool Interface::canHandleAction(int iAction, CvPlot* pPlot, bool bTestVisible)
	{
		return iAction >= 0 && iAction < GC.getNumActionInfos() && GC.getGame().canHandleAction(iAction, pPlot, bTestVisible);
	}

	bool Interface::canDoInterfaceMode(InterfaceModeTypes eInterfaceMode, CvSelectionGroup* pSelectionGroup)
	{
		return eInterfaceMode != NO_INTERFACEMODE && pSelectionGroup && pSelectionGroup->canDoInterfaceMode(eInterfaceMode);
	}

	// ---------------------------------------------------------------- popups

	void Interface::addPopup(CvPopupInfo* pInfo, PlayerTypes ePlayer, bool bImmediate, bool bFront)
	{
		if (!pInfo)
			return;
		const PlayerTypes player = ePlayer == NO_PLAYER ? GC.getGame().getActivePlayer() : ePlayer;
		// Over the network each game shows its own player's popups only, as the original's: another
		// human's come up on that player's machine. (Kept here, they piled up in that player's list,
		// which the saves keep: who loaded the host's save got every one since the game began.)
		if (player != GC.getGame().getActivePlayer() && GC.getGame().isNetworkMultiPlayer())
		{
			if (std::getenv("OC4_PLAY_LOG"))
				std::printf("  popup %d for player %d: shown on that player's machine\n", int(pInfo->getButtonPopupType()), int(player));
			delete pInfo;
			return;
		}
		if (std::getenv("OC4_PLAY_LOG"))
			std::printf("  popup %d queued for player %d\n", int(pInfo->getButtonPopupType()), int(player));
		// The player's list is what a save keeps of the popups not yet shown.
		if (!bImmediate)
		{
			CvPlayerAI::getPlayerNonInl(player).addPopup(pInfo, bFront);
			return;
		}
		m_queued.push_front({ pInfo, player, nullptr, true });
	}

	bool Interface::isPopupQueued()
	{
		const PlayerTypes active = GC.getGame().getActivePlayer();
		return !m_queued.empty() || (active != NO_PLAYER && !CvPlayerAI::getPlayerNonInl(active).getPopups().empty());
	}

	void Interface::queuePopup(Popup popup, bool front)
	{
		Queued q{ nullptr, popup.player == NO_PLAYER ? GC.getGame().getActivePlayer() : popup.player, std::make_unique<Popup>(std::move(popup)) };
		q.ready->player = q.player;
		if (std::getenv("OC4_PLAY_LOG"))
			std::printf("  script popup %d queued for player %d\n", q.ready->python, int(q.player));
		if (front)
			m_queued.push_front(std::move(q));
		else
			m_queued.push_back(std::move(q));
	}

	void Interface::getDisplayedButtonPopups(CvPopupQueue& infos)
	{
		// (the game's menu, and its "are you sure", are not part of the game: a save made from it
		// does not bring it back)
		if (m_popup && m_popup->info && m_popup->info->getButtonPopupType() != BUTTONPOPUP_MAIN_MENU &&
			m_popup->info->getButtonPopupType() != BUTTONPOPUP_CONFIRM_MENU)
			infos.push_back(m_popup->info);
	}

	void Interface::clearQueuedPopups()
	{
		for (const Queued& q : m_queued)
			delete q.info;
		m_queued.clear();
	}

	void Interface::popupSetHeaderString(CvPopup* pPopup, CvWString szText, uint)
	{
		if (pPopup)
			popupOf(pPopup)->header = szText;
	}

	void Interface::popupSetBodyString(CvPopup* pPopup, CvWString szText, uint, char*, CvWString szHelpText)
	{
		if (pPopup)
			popupOf(pPopup)->items.push_back({ .kind = Popup::Item::Kind::Text, .text = szText, .help = szHelpText });
	}

	void Interface::popupLaunch(CvPopup* pPopup, bool bCreateOkButton, PopupStates, int)
	{
		if (!pPopup)
			return;
		popupOf(pPopup)->launched = true;
		popupOf(pPopup)->okButton = bCreateOkButton;
	}

	void Interface::popupAddDDS(CvPopup* pPopup, const char* szIconFilename, int iWidth, int iHeight, CvWString szHelpText)
	{
		if (pPopup && szIconFilename)
			popupOf(pPopup)->items.push_back({ .kind = Popup::Item::Kind::Image, .help = szHelpText, .icon = szIconFilename, .width = iWidth, .height = iHeight });
	}

	void Interface::popupAddSeparator(CvPopup* pPopup, int)
	{
		if (pPopup)
			popupOf(pPopup)->items.push_back({ .kind = Popup::Item::Kind::Separator });
	}

	void Interface::popupCreateEditBox(CvPopup* pPopup, CvWString szDefaultString, WidgetTypes, CvWString szHelpText, int iGroup, PopupControlLayout,
		unsigned int, unsigned int)
	{
		if (pPopup)
			popupOf(pPopup)->items.push_back({ .kind = Popup::Item::Kind::Edit, .text = szDefaultString, .help = szHelpText, .group = iGroup });
	}

	void Interface::popupAddGenericButton(CvPopup* pPopup, CvWString szText, const char* szIcon, int iButtonId, WidgetTypes eWidgetType, int iData1,
		int iData2, bool bOption, PopupControlLayout ctrlLayout, unsigned int)
	{
		if (!pPopup)
			return;
		Popup::Item b{ .kind = Popup::Item::Kind::Button, .text = szText, .icon = szIcon ? szIcon : "", .id = iButtonId };
		b.stretch = ctrlLayout == POPUP_LAYOUT_STRETCH;
		b.widget.m_iData1 = iData1;
		b.widget.m_iData2 = iData2;
		b.widget.m_bOption = bOption;
		b.widget.m_eWidgetType = eWidgetType;
		popupOf(pPopup)->items.push_back(std::move(b));
	}

	void Interface::popupCreateRadioButtons(CvPopup* pPopup, int iNumButtons, int iGroup, WidgetTypes, PopupControlLayout)
	{
		for (int i = 0; pPopup && i < iNumButtons; ++i)
			popupOf(pPopup)->items.push_back({ .kind = Popup::Item::Kind::Radio, .id = i, .group = iGroup, .checked = i == 0 });
	}

	void Interface::popupSetRadioButtonText(CvPopup* pPopup, int iRadioButtonID, CvWString szText, int iGroup, CvWString szHelpText)
	{
		if (pPopup)
			for (Popup::Item& item : popupOf(pPopup)->items)
				if (item.kind == Popup::Item::Kind::Radio && item.group == iGroup && item.id == iRadioButtonID)
				{
					item.text = szText;
					item.help = szHelpText;
				}
	}

	void Interface::popupCreateCheckBoxes(CvPopup* pPopup, int iNumBoxes, int iGroup, WidgetTypes, PopupControlLayout)
	{
		for (int i = 0; pPopup && i < iNumBoxes; ++i)
			popupOf(pPopup)->items.push_back({ .kind = Popup::Item::Kind::Check, .id = i, .group = iGroup });
	}

	void Interface::popupSetCheckBoxText(CvPopup* pPopup, int iCheckBoxID, CvWString szText, int iGroup, CvWString szHelpText)
	{
		if (pPopup)
			for (Popup::Item& item : popupOf(pPopup)->items)
				if (item.kind == Popup::Item::Kind::Check && item.group == iGroup && item.id == iCheckBoxID)
				{
					item.text = szText;
					item.help = szHelpText;
				}
	}

	void Interface::popupSetCheckBoxState(CvPopup* pPopup, int iCheckBoxID, bool bChecked, int iGroup)
	{
		if (pPopup)
			for (Popup::Item& item : popupOf(pPopup)->items)
				if (item.kind == Popup::Item::Kind::Check && item.group == iGroup && item.id == iCheckBoxID)
					item.checked = bChecked;
	}

	void Interface::popupSetAsCancelled(CvPopup* pPopup)
	{
		if (pPopup)
			popupOf(pPopup)->cancelled = true;
	}

	bool Interface::popupIsDying(CvPopup* pPopup) { return pPopup && popupOf(pPopup)->cancelled; }

	void Interface::closePopup()
	{
		if (m_popup)
			delete m_popup->info;
		m_popup.reset();
	}

	namespace
	{
		// Popups of the multiplayer game and its administration: not here (the game menu, its
		// confirmations, the game's details and the scripts' screens are).
		bool launchable(ButtonPopupTypes type)
		{
			switch (type)
			{
			case BUTTONPOPUP_ADMIN:
			case BUTTONPOPUP_ADMIN_PASSWORD:
			case BUTTONPOPUP_DIPLOMACY:
			case BUTTONPOPUP_ADDBUDDY:
			case BUTTONPOPUP_FORCED_DISCONNECT:
			case BUTTONPOPUP_PITBOSS_DISCONNECT:
			case BUTTONPOPUP_KICKED:
				return false;
			default:
				return type >= 0; // (mods add their own; the DLL refuses what it does not know)
			}
		}
	}

	namespace
	{
		bool isMenu(const CvPopupInfo* info)
		{
			return info && (info->getButtonPopupType() == BUTTONPOPUP_MAIN_MENU || info->getButtonPopupType() == BUTTONPOPUP_CONFIRM_MENU);
		}
	}

	bool Interface::menuQueued() const
	{
		return std::ranges::any_of(m_queued, [](const Queued& q) { return isMenu(q.info); });
	}

	void Interface::updateMenuPopups(PlayerTypes active)
	{
		// (the menu up: kept as it is; the next one asked for this player, shown if it is the menu)
		if (active == NO_PLAYER || m_popup)
			return;
		const auto next = std::ranges::find_if(m_queued, [&](const Queued& q) { return q.player == active; });
		if (next != m_queued.end() && isMenu(next->info))
			updatePopups(active);
	}

	void Interface::updatePopups(PlayerTypes active)
	{
		if (active == NO_PLAYER)
			return;
		CvDLLButtonPopup& popups = CvDLLButtonPopup::getInstance();
		if (m_popup && !m_popup->info)
			return; // (a script's: nothing to check)
		if (m_popup)
		{
			// Still wanted (OnFocus cancels a choice made meanwhile), without moving the camera again.
			m_quietFocus = true;
			if (sounds)
				sounds->setQuiet(true);
			popups.OnFocus(reinterpret_cast<CvPopup*>(m_popup.get()), *m_popup->info);
			if (sounds)
				sounds->setQuiet(false);
			m_quietFocus = false;
			if (m_popup->cancelled)
				closePopup();
			return;
		}
		auto next = std::ranges::find_if(m_queued, [&](const Queued& q) { return q.player == active; });
		// (a stack attack's battles play, after the fact: what the game asks after them, a city
		// taken to keep or to raze, waits for their end, as it comes after a battle shown)
		if (Entities::replaying() && (next == m_queued.end() || !isMenu(next->info)))
			return;
		if (next == m_queued.end())
		{
			// (the city screen holds the next city's question until it is left, as the original's)
			if (isCityScreenUp())
				return;
			CvPopupInfo* info = CvPlayerAI::getPlayerNonInl(active).popFrontPopup();
			// (a save made from the game's menu before the fix above has it among the player's)
			while (info && (info->getButtonPopupType() == BUTTONPOPUP_MAIN_MENU || info->getButtonPopupType() == BUTTONPOPUP_CONFIRM_MENU))
			{
				delete info;
				info = CvPlayerAI::getPlayerNonInl(active).popFrontPopup();
			}
			if (!info)
				return;
			m_queued.push_front({ info, active });
			next = m_queued.begin();
		}
		// (the game's queued popups wait while a screen of its own or a talk is up, as the original's: a tech's splash first)
		if (next->info && (next->info->getButtonPopupType() == BUTTONPOPUP_PYTHON_SCREEN || !next->added) &&
			((screenUp && screenUp()) || (diplomacyUp && diplomacyUp())))
			return;
		if (next->ready)
		{
			// A script's popup, as it was filled.
			m_popup = std::move(next->ready);
			m_popup->serial = ++m_popupSerial;
			m_queued.erase(next);
			if (std::getenv("OC4_PLAY_LOG"))
				std::printf("  script popup %d: shown, %zu items\n", m_popup->python, m_popup->items.size());
			return;
		}
		m_popup = std::make_unique<Popup>();
		m_popup->info = next->info;
		m_popup->player = next->player;
		m_popup->serial = ++m_popupSerial;
		const bool added = next->added;
		m_queued.erase(next);
		CvPopup* const popup = reinterpret_cast<CvPopup*>(m_popup.get());
		const ButtonPopupTypes type = m_popup->info->getButtonPopupType();
		// (the espionage popups carry the turn slice they were made in and launch only in it, as
		// the original's do; the game has run on since)
		if (added && (type == BUTTONPOPUP_DOESPIONAGE || type == BUTTONPOPUP_DOESPIONAGE_TARGET))
			m_popup->info->setFlags(GC.getGame().getTurnSlice());
		const bool launched = launchable(type) && popups.launchButtonPopup(popup, *m_popup->info) && m_popup->launched;
		if (std::getenv("OC4_PLAY_LOG"))
			std::printf("  popup %d: %s, %zu items\n", int(type), launched ? "launched" : "not shown", m_popup->items.size());
		if (!launched)
		{
			closePopup(); // (the DLL found nothing to ask)
			return;
		}
		popups.OnFocus(popup, *m_popup->info);
		if (m_popup->cancelled)
			closePopup();
	}

	void Interface::answerPopup(int item, const std::vector<int>& radioItems, const std::vector<int>& checkedItems,
		const std::vector<std::pair<int, std::wstring>>& edits)
	{
		if (!m_popup)
			return;
		using Kind = Popup::Item::Kind;
		Popup& p = *m_popup;
		const auto at = [&](int i, Kind kind) { return i >= 0 && size_t(i) < p.items.size() && p.items[size_t(i)].kind == kind ? &p.items[size_t(i)] : nullptr; };
		PopupAnswer a; // (OK: button 0)
		if (const Popup::Item* clicked = at(item, Kind::Button))
		{
			a.button = clicked->id;
			// The button's own action first (train this, research that), as a widget does.
			if (clicked->widget.m_eWidgetType != WIDGET_GENERAL)
			{
				CvWidgetDataStruct widget = clicked->widget;
				CvDLLWidgetData::getInstance().executeAction(widget);
			}
		}
		// Every group answers: the radio button or entry chosen (the first unless another is), the
		// checkboxes as a bitfield, the edit box's text.
		for (const Popup::Item& it : p.items)
		{
			if (it.kind == Kind::Radio && (it.checked || !a.chosen.contains({ it.control, it.group })))
				a.chosen[{ it.control, it.group }] = it.id; // (the one marked chosen, else the first)
			else if (it.kind == Kind::Check && !a.checked.contains(it.group))
				a.checked[it.group] = 0;
			else if (it.kind == Kind::Edit && !a.edits.contains(it.group))
				a.edits[it.group] = it.text;
		}
		for (const int i : radioItems)
			if (const Popup::Item* it = at(i, Kind::Radio))
				a.chosen[{ it->control, it->group }] = it->id;
		for (const int i : checkedItems)
			if (const Popup::Item* it = at(i, Kind::Check))
				a.checked[it->group] |= 1 << it->id;
		for (const auto& [i, text] : edits)
			if (const Popup::Item* it = at(i, Kind::Edit))
				a.edits[it->group] = text;
		if (!p.info)
		{
			if (onPythonAnswer)
				onPythonAnswer(p, a);
			closePopup();
			return;
		}
		PopupReturn answer;
		answer.setButtonClicked(a.button);
		for (const auto& [key, id] : a.chosen)
			switch (key.first)
			{
			case Popup::Item::Control::RadioButtons: answer.setSelectedRadioButton(id, key.second); break;
			case Popup::Item::Control::PullDown: answer.setSelectedPulldownValue(id, key.second); break;
			case Popup::Item::Control::ListBox: answer.setSelectedListBoxValue(id, key.second); break;
			}
		for (const auto& [group, bits] : a.checked)
			answer.setCheckboxBitfield(bits, group);
		for (const auto& [group, text] : a.edits)
			answer.setEditBoxString(CvWString(text), group);
		CvDLLButtonPopup::getInstance().OnOkClicked(reinterpret_cast<CvPopup*>(&p), &answer, *p.info);
		closePopup();
	}

	void Interface::dismissPopup() { closePopup(); }

	CvUnit* Interface::getInterfacePlotUnit(const CvPlot* pPlot, int iIndex)
	{
		const TeamTypes team = GC.getGame().getActiveTeam();
		for (int i = 0; pPlot && i < pPlot->getNumUnits(); ++i)
			if (CvUnit* u = pPlot->getUnitByIndex(i); u && !u->isInvisible(team, false) && iIndex-- == 0)
				return u;
		return nullptr;
	}

	int Interface::getPlotListOffset()
	{
		const int perRow = std::max(1, plotListButtonsPerRow ? plotListButtonsPerRow() : 1), rows = std::max(1, GC.getMAX_PLOT_LIST_ROWS());
		if (isCityScreenUp())
			return (rows - 1) * perRow;
		int visible = 0;
		while (getInterfacePlotUnit(getSelectionPlot(), visible))
			++visible;
		const int used = std::min(rows, (visible + perRow - 1) / perRow);
		return (rows - used) * perRow;
	}

	void Interface::setCombatFocus(bool bNewValue)
	{
		m_combatFocus = bNewValue;
		// (CvUnit::setCombatUnit gives the focus to the active player's attacker, whether the battle
		// is shown or not: the selected unit then attacks)
		if (const CvUnit* head = getHeadSelectedUnit(); bNewValue && head && head->getOwner() == GC.getGame().getActivePlayer() && head->isAttacking())
			m_focusAttacker = head->getIDInfo();
	}

	void Interface::lookAt(NiPoint3 pt3Target, CameraLookAtTypes eType, NiPoint3 attackDirection)
	{
		// (a point of the map, as CvPlot::getPoint gives it: the map's centre at 0)
		CvMap& map = GC.getMap();
		const float size = float(GC.getPLOT_SIZE());
		if (size <= 0)
			return;
		const float x = pt3Target.x / size + float(map.getGridWidth()) / 2, y = pt3Target.y / size + float(map.getGridHeight()) / 2;
		if (x < 0 || y < 0 || x >= float(map.getGridWidth()) || y >= float(map.getGridHeight()))
			return;
		// A battle (CvUnit::updateCombat, the camera's focus on it): the camera glides over the point
		// half way from the attacker to the defender, as the original's: at the distance it has
		// (CAMERALOOKAT_BATTLE: the AI's attacks, or No Combat Zoom on), or close in and turned towards
		// the attack (CAMERALOOKAT_BATTLE_ZOOM_IN: MapWindow::enterBattleView).
		if (eType == CAMERALOOKAT_BATTLE || eType == CAMERALOOKAT_BATTLE_ZOOM_IN)
		{
			lookAtPointX = x, lookAtPointY = y;
			lookAtBattleZoom = eType == CAMERALOOKAT_BATTLE_ZOOM_IN;
			lookAtBattleDirX = attackDirection.x;
			return;
		}
		lookAtX = int(x), lookAtY = int(y);
	}

	void Interface::lookAtSelectionPlot(bool /*bRelease*/)
	{
		if (CvPlot* p = getSelectionPlot())
		{
			lookAtX = p->getX();
			lookAtY = p->getY();
		}
	}
}
