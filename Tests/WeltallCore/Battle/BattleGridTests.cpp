#include "Battle/BattleAi.h"
#include "Battle/BattleContext.h"
#include "Battle/BattleGrid.h"
#include "Battle/BattleParty.h"
#include "Battle/BattleProgram.h"
#include "Game/GameState.h"
#include "Game/PsxRandom.h"
#include "Graphics/GteMath.h"
#include "Media/GameFileIndex.h"
#include "Media/PsxExecutable.h"
#include "Support/GameDiscs.h"

#include <catch_amalgamated.hpp>

#include <initializer_list>
#include <memory>

using namespace Weltall;

namespace
{
	constexpr uint8 NoCell = FBattleGrid::NoCell;
	constexpr uint8 AttackMode = 5;
	constexpr uint8 MoveCode = 0xFD;

	uint16 SlotBit(uint8 Slot)
	{
		return static_cast<uint16>(1u << Slot);
	}

	uint8 Cell(uint8 Column, uint8 Row)
	{
		return static_cast<uint8>(Column * BattleGrid::Size + Row);
	}

	/** Slots in the battle standing where the stage put them: the party's 600 units from the enemies' along X. */
	struct FGridBattle
	{
		FGameState State;
		FPsxRandom Random{7};
		std::unique_ptr<FBattleContext> Context = std::make_unique<FBattleContext>();

		FGridBattle(std::initializer_list<uint8> Party, std::initializer_list<uint8> Enemies)
		{
			FBattleContext& C = *Context;
			C.GameState = &State;
			C.Random = &Random;
			uint16 Across = 900;
			for (const uint8 Slot : Party)
			{
				Stand(Slot, 1000, Across);
				Across = static_cast<uint16>(Across + 100);
			}
			Across = 950;
			for (const uint8 Slot : Enemies)
			{
				Stand(Slot, 1600, Across);
				Across = static_cast<uint16>(Across + 100);
			}
			C.Balance.bGridBattles = true;
		}

		void Stand(uint8 Slot, uint16 X, uint16 Z)
		{
			FBattleContext& C = *Context;
			C.InBattle[Slot] = true;
			C.Living = static_cast<uint16>(C.Living | SlotBit(Slot));
			C.Slots[Slot].Position = {X, Z};
			FBattleCombatant& Combatant = C.Combatants[Slot];
			Combatant.MaxHp = 500;
			Combatant.Hp = 500;
			Combatant.Attack = 30;
			Combatant.Defense = 10;
			Combatant.Hit = 90;
		}

		/** One entry of the enemy's action queue: an act of its command Command on Targets. */
		void QueueAct(uint8 Entry, uint8 Command, uint16 Targets)
		{
			const std::size_t At = Entry * 8u;
			Context->AiQueue[At] = 0x01;
			Context->AiQueue[At + 1] = Command;
			Context->AiQueue[At + 6] = static_cast<uint8>(Targets);
			Context->AiQueue[At + 7] = static_cast<uint8>(Targets >> 8);
		}

		bool HasMoveRecord() const
		{
			for (uint8 Index = 0; Index <= Context->PerformanceIndex && Index < FBattleContext::PerformanceCount; ++Index)
			{
				if (Context->Performances[Index].Code == MoveCode)
				{
					return true;
				}
			}
			return false;
		}
	};
}

TEST_CASE("Grid battles lay each side down its own column, spread over the rows in the order they stand", "[Battle]")
{
	FGridBattle Battle({0, 1, 2}, {3, 4});
	FBattleContext& Context = *Battle.Context;
	InitBattleGrid(Context);
	REQUIRE(Context.Grid.bActive);
	CHECK(Context.Grid.Cells[0] == Cell(0, 0));
	CHECK(Context.Grid.Cells[1] == Cell(0, 1));
	CHECK(Context.Grid.Cells[2] == Cell(0, 2));
	CHECK(Context.Grid.Cells[3] == Cell(2, 0));
	CHECK(Context.Grid.Cells[4] == Cell(2, 2));
	CHECK(Context.Grid.Cells[5] == NoCell);
	CHECK(BattleGridColumn(Context, 3) == 2);
	CHECK(BattleGridRow(Context, 4) == 2);
	// The columns 300 units apart along X (half the way to the enemies), the rows as far apart across.
	CHECK(Context.Slots[1].Position.X == 1000);
	CHECK(Context.Slots[1].Position.Z == 1000);
	CHECK(Context.Slots[0].Position.Z == 700);
	CHECK(Context.Slots[4].Position.X == 1600);
	CHECK(Context.Slots[4].Position.Z == 1300);
}

TEST_CASE("Grid battles count a diagonal as two steps, and reach the squares all around", "[Battle]")
{
	CHECK(BattleGridSteps(Cell(0, 0), Cell(0, 1)) == 1);
	CHECK(BattleGridSteps(Cell(0, 0), Cell(1, 1)) == 2);
	CHECK(BattleGridSteps(Cell(0, 0), Cell(2, 2)) == 4);

	FGridBattle Battle({0, 1}, {3});
	FBattleContext& Context = *Battle.Context;
	InitBattleGrid(Context);
	REQUIRE(Context.Grid.bActive);
	CHECK_FALSE(IsInBattleGridReach(Context, 0, 3));
	MoveOnBattleGrid(Context, 0, Cell(1, 0));
	CHECK(IsInBattleGridReach(Context, 0, 3));
	CHECK(IsInBattleGridReach(Context, 3, 0));
	MoveOnBattleGrid(Context, 0, Cell(1, 2));
	CHECK(IsInBattleGridReach(Context, 0, 3));
}

TEST_CASE("Grid battles step Up toward the enemies, Down back, Left and Right across, never off the grid", "[Battle]")
{
	FGridBattle Battle({0, 1, 2}, {3});
	FBattleContext& Context = *Battle.Context;
	InitBattleGrid(Context);
	REQUIRE(Context.Grid.Cells[0] == Cell(0, 0));
	CHECK(BattleGridNeighbour(Context, 0, BattleMenuEvents::Up) == Cell(1, 0));
	CHECK(BattleGridNeighbour(Context, 0, BattleMenuEvents::Right) == Cell(0, 1));
	CHECK(BattleGridNeighbour(Context, 0, BattleMenuEvents::Down) == NoCell);
	CHECK(BattleGridNeighbour(Context, 0, BattleMenuEvents::Left) == NoCell);
	CHECK(BattleGridNeighbour(Context, 0, BattleMenuEvents::Confirm) == NoCell);
}

TEST_CASE("Grid battles stand members sharing a square apart, and put them back after the rules move them", "[Battle]")
{
	FGridBattle Battle({0, 1, 2}, {3, 4});
	FBattleContext& Context = *Battle.Context;
	InitBattleGrid(Context);
	MoveOnBattleGrid(Context, 0, Cell(0, 1));
	CHECK(Context.Grid.Cells[0] == Cell(0, 1));
	CHECK(Context.Grid.Stack[0] == 1);
	CHECK(Context.Slots[0].Position.X == 1000);
	CHECK(Context.Slots[0].Position.Z == 1100);
	Context.Slots[0].Position = {1234, 567};
	SettleOnBattleGrid(Context, 0);
	CHECK(Context.Slots[0].Position.X == 1000);
	CHECK(Context.Slots[0].Position.Z == 1100);
}

TEST_CASE("Grid battles charge a step 1 AP on foot", "[Battle]")
{
	FGridBattle Battle({0}, {3});
	FBattleContext& Context = *Battle.Context;
	InitBattleGrid(Context);
	Context.Party.ApLeft = 1;
	CHECK(BattleGridStepCost(Context, 0) == 1);
	REQUIRE(CanPayBattleGridStep(Context, 0));
	PayBattleGridStep(Context, 0);
	CHECK(Context.Party.ApLeft == 0);
	CHECK_FALSE(CanPayBattleGridStep(Context, 0));
	CHECK_FALSE(CanPayBattleGridStep(Context, 3));
}

TEST_CASE("Grid battles' enemies close in on the member they hit, hit it, and back off with the steps left", "[Battle]")
{
	FGridBattle Battle({0}, {3});
	FBattleContext& Context = *Battle.Context;
	Context.Commands[FBattleContext::EnemyCommandIndex(0)].Power = 20;
	Context.Commands[FBattleContext::EnemyCommandIndex(0)].HitBonus = 60;
	InitBattleGrid(Context);
	REQUIRE(Context.Grid.Cells[0] == Cell(0, 1));
	REQUIRE(Context.Grid.Cells[3] == Cell(2, 1));
	PrepareBattleEnemyActions(Context, 3);
	CHECK(Context.Grid.StepsLeft[3] == BattleGrid::EnemySteps);
	Battle.QueueAct(0, 0, SlotBit(0));
	ExecuteBattleAiQueue(Context, 3);
	REQUIRE(Context.Fault == EBattleFault::None);
	// One step took it within reach, and the show walks it up for the hit.
	CHECK(Context.Grid.Cells[3] == Cell(1, 1));
	CHECK(Context.Grid.StepsLeft[3] == BattleGrid::EnemySteps - 1);
	CHECK(Battle.HasMoveRecord());
	CHECK(Context.Grid.Acted[3]);
	FinishBattleAiQueue(Context, 3);
	CHECK(Context.Grid.Cells[3] == Cell(2, 1));
	CHECK(Context.Grid.StepsLeft[3] == BattleGrid::EnemySteps - 2);
	CHECK_FALSE(Context.Grid.Acted[3]);
}

TEST_CASE("Grid battles' enemies drop a hit they cannot reach", "[Battle]")
{
	FGridBattle Battle({0}, {3});
	FBattleContext& Context = *Battle.Context;
	InitBattleGrid(Context);
	BeginBattleGridEnemyActions(Context, 3);
	Context.Grid.StepsLeft[3] = 0;
	CHECK_FALSE(CloseInOnBattleGrid(Context, 3, 0));
	CHECK(Context.Grid.Cells[3] == Cell(2, 1));
	CHECK_FALSE(Context.Grid.Acted[3]);
	BackOffOnBattleGrid(Context, 3);
	CHECK(Context.Grid.Cells[3] == Cell(2, 1));
}

TEST_CASE("Grid battles' enemies reach a far corner within their steps", "[Battle]")
{
	FGridBattle Battle({0}, {3});
	FBattleContext& Context = *Battle.Context;
	InitBattleGrid(Context);
	MoveOnBattleGrid(Context, 0, Cell(0, 2));
	MoveOnBattleGrid(Context, 3, Cell(2, 0));
	BeginBattleGridEnemyActions(Context, 3);
	REQUIRE(CloseInOnBattleGrid(Context, 3, 0));
	CHECK(IsInBattleGridReach(Context, 3, 0));
	CHECK(Context.Grid.StepsLeft[3] == BattleGrid::EnemySteps - 2);
}

TEST_CASE("Without grid battles the grid stays idle and every hit reaches", "[Battle]")
{
	FGridBattle Battle({0}, {3});
	FBattleContext& Context = *Battle.Context;
	Context.Balance.bGridBattles = false;
	Context.Commands[FBattleContext::EnemyCommandIndex(0)].Power = 20;
	CHECK_FALSE(Context.Grid.bActive);
	CHECK(IsInBattleGridReach(Context, 0, 3));
	CHECK_FALSE(BattleGridNeedsReach(Context, 3, 0, SlotBit(0)));
	CHECK_FALSE(BattlePartyAttackNeedsReach(Context, 0));
	CHECK(BattleGridNeighbour(Context, 0, BattleMenuEvents::Up) == NoCell);
	PrepareBattleEnemyActions(Context, 3);
	Battle.QueueAct(0, 0, SlotBit(0));
	ExecuteBattleAiQueue(Context, 3);
	CHECK(Context.Fault == EBattleFault::None);
	CHECK_FALSE(Battle.HasMoveRecord());
	CHECK(Context.Slots[3].Position.X == 1600);
}

namespace
{
	struct FProgram
	{
		TResult<FBattleProgramTables> Tables = MakeError("not read");
		TResult<FGteArctangents> Arctangents = MakeError("not read");
	};

	FProgram ReadProgram(const FIso9660& Disc)
	{
		FProgram Program;
		const auto Executable = ReadBootExecutable(Disc);
		REQUIRE(Executable);
		const auto Index = FGameFileIndex::Read(*Executable);
		REQUIRE(Index);
		Program.Tables = FBattleProgramTables::Load(Disc.Image(), *Index);
		Program.Arctangents = FGteArctangents::Read(*Executable);
		REQUIRE(Program.Tables);
		REQUIRE(Program.Arctangents);
		return Program;
	}
}

TEST_CASE("Grid battles: L2 steps a member toward the enemies for 1 AP, and its attack waits until a foe is in reach", "[Battle]")
{
	REQUIRE_DISC(Disc, EDiscRelease::UsaDisc1);
	const FProgram Program = ReadProgram(*Disc);
	FGridBattle Battle({0}, {3});
	FBattleContext& Context = *Battle.Context;
	Context.Program = &*Program.Tables;
	Context.Arctangents = &*Program.Arctangents;
	Context.Combatants[0].Character = 0;
	Context.PartyCharacters = {0, FBattleContext::NoCharacter, FBattleContext::NoCharacter};
	Context.ApRecords[0].ApPerTurn = 3;
	Context.SlotTargets[0] = 3;
	Context.TurnActor = 0;
	for (int32 Command = 0; Command < 7; ++Command)
	{
		Context.Commands[FBattleContext::PartyCommandIndex(0, Command)].Power = 5;
	}
	InitBattleGrid(Context);
	REQUIRE(Context.Grid.Cells[0] == Cell(0, 1));

	auto Step = [&Context](uint8 Press)
	{
		if (Context.Party.TurnIcons[0] == 3)
		{
			Context.Party.TurnIcons[0] = 1;
		}
		StepBattlePartyTurn(Context, TakeBattleMenuPress(Context, Press));
		REQUIRE(Context.Fault == EBattleFault::None);
	};
	auto Steps = [&Step](std::initializer_list<uint8> Presses)
	{
		for (const uint8 Press : Presses)
		{
			Step(Press);
		}
	};

	BeginBattlePartyTurn(Context, 0);
	Steps({BattleMenuEvents::Nothing, BattleMenuEvents::Nothing});
	REQUIRE(Context.Party.ApLeft == 3);
	// Attack refused: the enemy stands two columns away.
	Steps({BattleMenuEvents::Confirm, BattleMenuEvents::Nothing, BattleMenuEvents::Nothing});
	CHECK(Context.Party.MenuState != AttackMode);
	CHECK(Context.Party.ApLeft == 3);
	// L2, then Up: a step toward the enemies for 1 AP, the member walking there.
	Steps({BattleMenuEvents::L2, BattleMenuEvents::Nothing, BattleMenuEvents::Up, BattleMenuEvents::Nothing, BattleMenuEvents::Nothing});
	CHECK(Context.Grid.Cells[0] == Cell(1, 1));
	CHECK(Context.Party.ApLeft == 2);
	CHECK(Context.Party.bGridWalk);
	// The show's walk ends; Cancel goes back to the ring.
	Context.bActionsPlayed = true;
	Steps({BattleMenuEvents::Nothing, BattleMenuEvents::Nothing, BattleMenuEvents::Cancel, BattleMenuEvents::Nothing});
	CHECK_FALSE(Context.Party.bGridWalk);
	CHECK_FALSE(Context.bActionsPlayed);
	CHECK(Context.Party.ApLeft == 2);
	REQUIRE(IsInBattleGridReach(Context, 0, 3));
	// Within reach the attack goes ahead.
	Steps({BattleMenuEvents::Confirm, BattleMenuEvents::Nothing, BattleMenuEvents::Nothing});
	CHECK(Context.Party.MenuState == AttackMode);
}
