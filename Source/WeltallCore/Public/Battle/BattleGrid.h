#pragma once

#include "Foundation/Types.h"

namespace Weltall
{
	struct FBattleContext;

	/**
	 * Grid battles (FGameBalance::bGridBattles), Weltall's own: the stage is a 3x3 grid laid from the party's side
	 * (column 0) to the enemies' (column 2), and every combatant stands in one of its squares, as many as like in one.
	 *
	 * - A step to a square beside (not diagonal) costs a party member 1 AP of its turn, or a gear the fuel of its
	 *   weakest attack; a diagonal is two steps. L2 in the command ring steps the member (Up toward the enemies' side,
	 *   Down back, Left and Right across the rows), and AP left after a combo may be spent stepping back.
	 * - A physical attack needs its one target in the attacker's square or one beside it, diagonals too; Ether, items,
	 *   Billy's guns and attacks on several targets reach anywhere.
	 * - An enemy has BattleGrid::EnemySteps steps a turn: out of reach of the one it attacks it steps closer first, and
	 *   drops the attack if it still cannot reach; steps left after attacking take it back toward its side.
	 *
	 * - A step is shown as the leap (sprite animation 3) the fighters take between their places, from where the member
 *   stood to its new square's stand; a walk home after walking out to a target stays the original's.
 *
 * Nothing changes while the option is off: the grid stays idle (FBattleGrid::bActive false) and every check passes.
	 */
	namespace BattleGrid
	{
		inline constexpr uint8 Size = 3;
		inline constexpr uint8 EnemySteps = 3;
	}

	/** The grid set up with the placement: each side's members spread over the rows of its column, standing in their squares. */
	WELTALLCORE_API void InitBattleGrid(FBattleContext& Context);

	/** Slot's square's column and row (0-2); NoCell's for a slot off the grid. */
	WELTALLCORE_API uint8 BattleGridColumn(const FBattleContext& Context, uint8 Slot);
	WELTALLCORE_API uint8 BattleGridRow(const FBattleContext& Context, uint8 Slot);

	/** The steps from one square to another, a diagonal two. */
	WELTALLCORE_API uint8 BattleGridSteps(uint8 From, uint8 To);

	/** Target stands in Actor's square or one beside it (diagonals too). True while the grid is idle. */
	WELTALLCORE_API bool IsInBattleGridReach(const FBattleContext& Context, uint8 Actor, uint8 Target);

	/**
	 * Whether Actor's command Command (its number in the actor's table) on Targets must reach: an active grid, a
	 * physical command (no Ether flag) on one target of the other side, and not Billy's guns.
	 */
	WELTALLCORE_API bool BattleGridNeedsReach(FBattleContext& Context, uint8 Actor, uint8 Command, uint16 Targets);

	/** A party member's physical attack (its Attack and Combo commands): needs reach unless Billy's guns or the grid is idle. */
	WELTALLCORE_API bool BattlePartyAttackNeedsReach(const FBattleContext& Context, uint8 Slot);

	/** The square one step from Slot's the way of Direction (BattleMenuEvents Right, Down, Left, Up); NoCell off the grid. */
	WELTALLCORE_API uint8 BattleGridNeighbour(const FBattleContext& Context, uint8 Slot, uint8 Direction);

	/** Slot steps into Cell: it takes the first stand free there, and its position (where it walks home to) is that stand. */
	WELTALLCORE_API void MoveOnBattleGrid(FBattleContext& Context, uint8 Slot, uint8 Cell);

	/** Slot's position put back on its square's stand, after the rules moved it between the stage's groups. Idle grid: nothing. */
	WELTALLCORE_API void SettleOnBattleGrid(FBattleContext& Context, uint8 Slot);

	/** What a party member's step costs: 1 AP on foot, a gear's weakest attack's fuel (at least 1) in one. */
	WELTALLCORE_API uint16 BattleGridStepCost(FBattleContext& Context, uint8 Slot);

	/** Whether the member can pay for a step now: the turn's AP left on foot, the gear's fuel in one. */
	WELTALLCORE_API bool CanPayBattleGridStep(FBattleContext& Context, uint8 Slot);

	/** A step paid for: the AP from the turn's, or the fuel from the gear's. */
	WELTALLCORE_API void PayBattleGridStep(FBattleContext& Context, uint8 Slot);

	/** An enemy's actions begin (its turn, a reaction or an on-hit script): its steps for them. */
	WELTALLCORE_API void BeginBattleGridEnemyActions(FBattleContext& Context, uint8 Enemy);

	/**
	 * An enemy's act on Target that must reach it: steps closer while it has steps and Target is out of reach.
	 * Returns whether Target is then in reach (the act goes ahead, and the enemy may back off after it).
	 */
	WELTALLCORE_API bool CloseInOnBattleGrid(FBattleContext& Context, uint8 Enemy, uint8 Target);

	/** An enemy's actions end: after acting, its steps left take it back toward its side's column. */
	WELTALLCORE_API void BackOffOnBattleGrid(FBattleContext& Context, uint8 Enemy);
}
